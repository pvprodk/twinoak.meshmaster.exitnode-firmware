#include "WifiLink.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_system.h>

#include <cstdio>
#include <cstring>

#include <agent/Backoff.h>
#include <agent/Log.h>

#include "Hostname.h"

// **The Arduino core's own network layer, which the WiFi driver used to drag in** (task
// p1.35-100). `tcpipInit()` makes `esp_netif_init()`'s lwIP thread and then, in
// `_start_network_event_task()` (WiFiGeneric.cpp L554-583 at the pinned core 2.0.17), the core's
// `_arduino_event_group`, its 32-entry `_arduino_event_queue` and its 4 kB `arduino_events` task.
// It is reached from exactly two places in the whole core - `wifiLowLevelInit()` (L661), which is
// the WiFi driver, and the core's own `ETHClass::begin()` (Ethernet/src/ETH.cpp L237 and L379),
// which this firmware does not use: the CH390 library calls `esp_netif_init()` and
// `esp_event_loop_create_default()` itself (ESP32_CH390.cpp L426-431) and makes none of the three.
//
// The core declares it in no header; `ETH.cpp` L46 declares it beside its own two calls, and this
// is the same declaration with the return type the definition actually has (WiFiGeneric.cpp L615).
// A free function's return type is not part of its mangled name, so both resolve to the one
// symbol.
extern bool tcpipInit();

namespace mm {

namespace {

constexpr uint32_t kAttemptTimeoutMs = 20000;   // one attempt gets this long to reach GOT_IP
constexpr uint32_t kFirstBackoffMs = 5000;      // then 5 s, 10 s, 20 s ... up to
constexpr uint32_t kMaxBackoffMs = 5 * 60000;   // five minutes between attempts
constexpr uint32_t kPollMs = 250;

void wipe(char* buf, size_t len) {
  volatile char* p = buf;
  for (size_t i = 0; i < len; i++) p[i] = 0;
}

const char* authName(wifi_auth_mode_t mode) {
  switch (mode) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "wep";
    case WIFI_AUTH_WPA_PSK: return "wpa";
    case WIFI_AUTH_WPA2_PSK: return "wpa2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "wpa/wpa2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "wpa2-enterprise";
    case WIFI_AUTH_WPA3_PSK: return "wpa3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "wpa2/wpa3";
    default: return "other";
  }
}

}  // namespace

void WifiLink::begin(SettingsStore& settings) {
  settings_ = &settings;
  WiFi.persistent(false);       // the settings store is the one copy of the credentials on flash
  WiFi.setAutoReconnect(false);  // the backoff below is the reconnect policy, and it is visible
  nameThisBoard();               // before WiFi.mode(WIFI_STA), which is the call that takes it
  // Modem sleep off, once and for every start there will ever be. While the driver is down this
  // call only writes the core's own `_sleepEnabled` static (WiFiGeneric.cpp L1377 at the pinned
  // core, which skips `esp_wifi_set_ps` when the mode is not STA) - and the core applies that
  // static with `esp_wifi_set_ps` on **every** ARDUINO_EVENT_WIFI_STA_START (L1046). So a station
  // started again after a `stopDriver()` comes up with sleep off too, and this line stays here.
  WiFi.setSleep(false);
  // **The core's network layer, on every board and whether the driver starts or not** (task
  // p1.35-100), and this line is deliberately outside the `if (wanted_)` under it. Until task
  // p1.31-91 the `WiFi.mode(WIFI_STA)` below ran unconditionally and reached `tcpipInit()`
  // through `wifiLowLevelInit()`; after it, a board whose cable carries from boot never set a
  // mode, so the core's `_arduino_event_group` was never made - and
  // `wifi_dns_found_callback()` (WiFiGeneric.cpp L1551-1557) sets a bit on that group with no
  // null check, where the four accessors beside it (L907-938) all have one. So the first name the
  // uplink's `WiFiClientSecure` looked up through `WiFi.hostByName()` panicked the board in
  // `xEventGroupSetBits`, seconds after boot, and the trial rolled 0.7.16 back on the one
  // ThinkNode M7 on PoE there is. Calling it here puts the boot back to what 0.7.15's was with
  // the WiFi driver alone left out: the call is idempotent (`static bool initialized`,
  // WiFiGeneric.cpp L616) and `WiFi.mode(WIFI_STA)` below reaches it again on a board that does
  // start the driver, so a Heltec's sequence of WiFi calls is unchanged.
  //
  // It answers false only when `esp_netif_init()` or one of those three allocations failed, which
  // is a board with no network at all on either link - and on a board nobody can reach with a
  // cable the only way that is ever known is a line like this one in the log ring.
  if (!tcpipInit()) {
    LOG_W("wifi: the core's network layer would not start; no name can be looked up on either link");
  }
  // The driver itself (task p1.31-91). On a board with one network port `wanted_` is true for
  // ever and the station comes up here exactly as it always did. On a board with a cable
  // src/main.cpp has called `stop()` before this, so `wanted_` is false and **nothing is
  // started**: the choice starts it with `start()` when the cable cannot carry.
  if (wanted_) {
    WiFi.mode(WIFI_STA);
    driverOn_ = true;
  }
  LOG_I("wifi: mac %s, name %s", macText_, hostname_);
  reconfigure();
}

// **Off means stopped, not merely disconnected** (task p1.31-91). Until that task a ThinkNode M7
// on PoE whose cable carried ran its WiFi driver from boot with sleep off, joined to nothing: a
// station in STA mode keeps its receiver on, and its netif, its buffers and its task are
// allocated whether anything joins or not.
//
// `WiFi.mode(WIFI_OFF)` is the call the pinned Arduino core (2.0.17,
// packages/framework-arduinoespressif32/libraries/WiFi/src/WiFiGeneric.cpp) gives for that.
// `WiFiGenericClass::mode()` (L1249) takes the `espWiFiStop()` branch when it is asked for no
// mode where there was one (L1259), and `espWiFiStop()` (L728) is `esp_wifi_stop()` and then
// `wifiLowLevelDeinit()`'s `esp_wifi_deinit()` (L705): the driver's static and dynamic TX/RX
// buffers freed, its task deleted, the radio off.
//
// **What it leaves allocated**, which is why a stop is not a boot and a start after one is not a
// first start: the two netifs `wifiLowLevelInit()` made - `esp_netif_create_default_wifi_sta()`
// and `..._ap()` (L665-670) - are cached in the core's own `esp_netifs[]` and are destroyed by
// nothing, and `tcpipInit()`'s lwIP thread, its `arduino_events` task (4 kB of stack) and its
// 32-entry queue (L554-583) are made once and stay. A board whose cable carries from boot makes
// **none** of them, which is the whole of what this task saves there; a board that fell back to
// WiFi once and came home again keeps them for the rest of its boot.
void WifiLink::startDriver() {
  if (driverOn_) return;
  // The name before the mode, for the reason `nameThisBoard()` gives at length: `setHostname()`
  // only fills a static buffer and `mode()` is the one call that pushes it onto the station's
  // netif. After a `WIFI_OFF` the next `WIFI_STA` is a real change of mode, so the push happens
  // again - and it happens with this board's name rather than the core's own.
  WiFi.setHostname(hostname_);
  WiFi.mode(WIFI_STA);
  driverOn_ = true;
  LOG_I("wifi: the driver was started");
}

void WifiLink::stopDriver() {
  if (!driverOn_) return;
  WiFi.mode(WIFI_OFF);
  driverOn_ = false;
  LOG_I("wifi: the driver was stopped");
}

// The name the DHCP request carries (task p1.22-74), and why it is set here and not anywhere else.
//
// At the Arduino core this repository pins (2.0.17,
// packages/framework-arduinoespressif32/libraries/WiFi/src/WiFiGeneric.cpp) `WiFi.setHostname()`
// writes nothing to the network stack: it copies the name into a static buffer
// (`set_esp_netif_hostname`, L292). The **one** call that pushes that buffer onto the station's
// netif - and so onto the DHCP request lwIP makes from it - is `WiFiGenericClass::mode()`, which
// does `set_esp_interface_hostname(ESP_IF_WIFI_STA, get_esp_netif_hostname())` at L1265 right
// after it has created the netifs and started the driver. `mode()` returns at its first line when
// the mode it is asked for is the mode already in force (L1249), so the push happens at a
// **change** of mode and nowhere else: a name set after a `WiFi.mode(WIFI_STA)` that was already
// in force is a name the network never hears. Hence the order above, and hence the rail in
// test/test_hostname that reads this file and fails if the two calls ever swap.
//
// Since task p1.31-91 a board with a cable stops its driver with `WiFi.mode(WIFI_OFF)` and starts
// it again, so there can be more than one such change in a boot - and `startDriver()` hands the
// name over again before each one, because `WIFI_OFF` -> `WIFI_STA` is exactly the change that
// pushes it.
//
// The six bytes come from `esp_read_mac(ESP_MAC_WIFI_STA)`, which reads the eFuse and needs no
// WiFi driver - `WiFi.macAddress()` goes through `esp_wifi_get_mac()`, which has nothing to answer
// with until `mode()` has run, which is too late. The two give the same address: the station MAC
// is the base MAC (esp_mac.h at framework-espidf 4.4.7), which is what the core's own default name
// is built from too.
//
// `CONFIG_LWIP_LOCAL_HOSTNAME` ("espressif", sdkconfig.defaults L1464) is lwIP's fallback for a
// netif nobody named; it is not what this board announced, because the core's `mode()` names the
// station every time - as `esp32s3-XXYYZZ`, the last three bytes of this same MAC, until this
// task. Reading it is how that was established; it is left alone.
void WifiLink::nameThisBoard() {
  uint8_t mac[6] = {0};
  const esp_err_t err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
  if (err != ESP_OK) {
    // Nothing to build a name from. The core's own default name stands, and `status` says so
    // rather than printing six zeroes as though they were an address.
    LOG_W("wifi: the station address could not be read (%d), so this board keeps the framework's name", err);
    std::snprintf(macText_, sizeof macText_, "unknown");
    std::snprintf(hostname_, sizeof hostname_, "unknown");
    return;
  }
  macToText(mac, macText_, sizeof macText_);
  hostnameFromMac(mac, hostname_, sizeof hostname_);
  WiFi.setHostname(hostname_);
}

void WifiLink::reconfigure() {
  ssid_[0] = '\0';
  settings_->get(*findKey("wifi.ssid"), ssid_, sizeof ssid_);
  WiFi.disconnect(false, false);
  backoffMs_ = 0;
  attempts_ = 0;
  if (ssid_[0] == '\0') {
    state_ = State::Off;
    LOG_I("wifi: off, wifi.ssid is unset");
    return;
  }
  // On a board whose cable carries, a `set wifi.ssid` records the fallback and starts nothing:
  // the choice is what starts it, when the cable cannot carry (src/net/LinkChoice.h).
  if (!wanted_) {
    state_ = State::Stopped;
    LOG_I("wifi: not started, the cable carries");
    return;
  }
  startAttempt();
}

void WifiLink::start() {
  if (wanted_) return;
  wanted_ = true;
  startDriver();  // the driver first: reconfigure() below joins, and a join needs a station
  reconfigure();  // re-reads wifi.ssid and wifi.pass, so a key set while it was down is in force
}

void WifiLink::stop() {
  wanted_ = false;
  if (state_ == State::Off || state_ == State::Stopped) {
    // Nothing was joined - a board with no `wifi.ssid`, or one already stopped - but the driver
    // may still be running, and this is the call that turns it off.
    stopDriver();
    return;
  }
  WiFi.disconnect(false, false);
  stopDriver();  // and out of STA mode altogether: off means stopped (task p1.31-91)
  state_ = State::Stopped;
  backoffMs_ = 0;
  attempts_ = 0;
  LOG_I("wifi: stopped");
}

void WifiLink::startAttempt() {
  char pass[64] = {0};
  const size_t n = settings_->get(*findKey("wifi.pass"), pass, sizeof pass);
  attempts_++;
  attemptStartedAt_ = millis();
  state_ = State::Connecting;
  LOG_I("wifi: connecting to %s (attempt %u)", ssid_, static_cast<unsigned>(attempts_));
  if (n == 0) {
    LOG_W("wifi: wifi.pass is unset, trying the network as open");
    WiFi.begin(ssid_);
  } else {
    WiFi.begin(ssid_, pass);
  }
  wipe(pass, sizeof pass);
}

void WifiLink::scheduleRetry() {
  // The sequence is the one the server loop backs off with (agent/Backoff.h) at this link's own
  // numbers, and the wait carries jitter: after a power cut every board in the house wakes at
  // the same second, and a router that is still booting refuses them all together.
  backoffMs_ = nextBackoffMs(backoffMs_, kFirstBackoffMs, kMaxBackoffMs);
  waitMs_ = withJitter(backoffMs_, esp_random());
  nextAttemptAt_ = millis() + waitMs_;
  state_ = State::Waiting;
  WiFi.disconnect(false, false);
  LOG_W("wifi: not connected, next attempt in %lu s (the %lu s step, jittered)",
        static_cast<unsigned long>(waitMs_ / 1000), static_cast<unsigned long>(backoffMs_ / 1000));
}

void WifiLink::loop() {
  const uint32_t now = millis();
  if (now - lastPoll_ < kPollMs) return;
  lastPoll_ = now;

  switch (state_) {
    case State::Off:
    case State::Stopped:
      return;

    case State::Connecting:
      if (WiFi.status() == WL_CONNECTED) {
        state_ = State::Connected;
        connects_++;
        backoffMs_ = 0;
        edge_ = true;
        LOG_I("wifi: connected, %s, rssi %d dBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
      } else if (now - attemptStartedAt_ > kAttemptTimeoutMs) {
        scheduleRetry();
      }
      return;

    case State::Connected:
      if (WiFi.status() != WL_CONNECTED) {
        drops_++;
        LOG_W("wifi: link dropped");
        scheduleRetry();
      }
      return;

    case State::Waiting:
      if (static_cast<int32_t>(now - nextAttemptAt_) >= 0) startAttempt();
      return;
  }
}

bool WifiLink::takeConnectedEdge() {
  const bool e = edge_;
  edge_ = false;
  return e;
}

void WifiLink::describe(char* out, size_t cap) const {
  if (out == nullptr || cap == 0) return;
  out[0] = '\0';
  int n = 0;
  switch (state_) {
    case State::Off:
      // A board with one network port runs its driver from boot whether a network is set or not,
      // and this line is word for word what it was there. A board with a cable never started it,
      // and says so (task p1.31-91).
      n = std::snprintf(out, cap, "off, wifi.ssid is unset%s", driverOn_ ? "" : " and the driver is stopped");
      break;
    case State::Stopped:
      n = std::snprintf(out, cap, "off, the cable carries; %s is the fallback and the driver is stopped (%u connects, %u drops)",
                        ssid_, static_cast<unsigned>(connects_), static_cast<unsigned>(drops_));
      break;
    case State::Connecting:
      n = std::snprintf(out, cap, "connecting to %s, attempt %u", ssid_, static_cast<unsigned>(attempts_));
      break;
    case State::Connected:
      n = std::snprintf(out, cap, "connected to %s, %s, rssi %d dBm (%u connects, %u drops)", ssid_,
                        WiFi.localIP().toString().c_str(), WiFi.RSSI(), static_cast<unsigned>(connects_),
                        static_cast<unsigned>(drops_));
      break;
    case State::Waiting: {
      const int32_t left = static_cast<int32_t>(nextAttemptAt_ - millis());
      n = std::snprintf(out, cap, "waiting to retry %s in %ld s (attempt %u failed, %u drops)", ssid_,
                        static_cast<long>(left > 0 ? left / 1000 : 0), static_cast<unsigned>(attempts_),
                        static_cast<unsigned>(drops_));
      break;
    }
  }
  // The address and the name on every state's line (task p1.22-74). The link being down is exactly
  // when a person reads this line and goes to reserve an address in their router, and the two are
  // known from `begin()` whether there is a link or not.
  if (n > 0 && static_cast<size_t>(n) < cap) {
    std::snprintf(out + n, cap - static_cast<size_t>(n), ", mac %s, name %s", macText_, hostname_);
  }
}


void WifiLink::scan(Stream& out) {
  // A board whose cable carries has no WiFi driver running at all (task p1.31-91) and a scan
  // needs one, so the command **borrows** it: started here, given back below. The state machine
  // above is not touched and nothing is joined, so the board is in the state it was in when the
  // command returns - and a board whose driver was already running is scanned exactly as before.
  const bool borrowed = !driverOn_;
  if (borrowed) startDriver();
  out.println("scanning...");
  const int n = WiFi.scanNetworks(false, false);
  if (n < 0) {
    out.println("scan failed");
  } else {
    for (int i = 0; i < n; i++) {
      out.printf("  %-32s  ch %2d  %4d dBm  %s\r\n", WiFi.SSID(i).c_str(), WiFi.channel(i), WiFi.RSSI(i),
                 authName(WiFi.encryptionType(i)));
    }
    out.printf("%d network%s\r\n", n, n == 1 ? "" : "s");
  }
  WiFi.scanDelete();
  if (borrowed) stopDriver();
  // 200, not the 160 this was: the longest line describe() can write is the `Stopped` one, which
  // is a 32-character SSID, the two counts and the `, mac ..., name ...` suffix every state carries.
  char line[200];
  describe(line, sizeof line);
  // The one line that says the driver was borrowed, before the state line - which is the state
  // after it was given back, and so says `the driver is stopped` again.
  if (borrowed) out.println("the driver was off, so it was started for this scan and stopped again");
  out.printf("wifi: %s\r\n", line);
}

}  // namespace mm
