// WiFi, station mode, from the settings: join, and rejoin with backoff when the link drops.
//
// One `Link` (src/net/Link.h, task p1.28-82), and for a Heltec the only one: everything above the
// network - the server's client, the observer, the trial, the fetch, the clock - holds the link
// that carries and never this class. What stays this class's own is WiFi's own: the `wifi`
// command's scan, the `wifi.*` keys and the `reconfigure()` a `set wifi.*` calls.
//
// On a board that also has a cable (src/net/EthLink.h) WiFi is **the fallback**: it runs only
// while the cable cannot carry, started and stopped by the rule in src/net/LinkChoice.h, so that
// one interface is up at a time. `start()` and `stop()` are that, and nothing else calls them - a
// board with one network port never leaves the state machine below.
//
// **Off means stopped, not merely disconnected** (task p1.31-91). On such a board the driver is
// not started at boot at all, is started when the choice first wants WiFi, and is put back in
// `WIFI_OFF` - `esp_wifi_stop()` and `esp_wifi_deinit()` under the pinned Arduino core - when the
// choice no longer wants it. So a ThinkNode M7 whose cable carries, and one with no `wifi.ssid`
// at all, has no WiFi driver running, no station netif and no radio on. A board with one network
// port is unchanged: its driver comes up in `begin()` and nothing ever stops it. `wifi` still
// scans on either: the command borrows the driver for the scan and gives it back.
//
// **What the driver must not take with it is the core's own network layer** (task p1.35-100).
// `begin()` calls `tcpipInit()` outside that `if (wanted_)`, because the Arduino core makes its
// `_arduino_event_group` nowhere else and `WiFi.hostByName()` - which every `WiFiClientSecure`
// connection to a name goes through - sets a bit on that group from a callback that does not
// check it for null. Without the call a board whose cable carries from boot panics at the first
// server call; with it, such a board's boot is what 0.7.15's was with the driver alone left out.
// test/test_network_events is the rail that keeps the call where it is.
//
// The passphrase is read from NVS into a stack buffer for the one call that needs it and wiped
// after; the driver's own habit of persisting credentials in its NVS namespace is turned off
// (WiFi.persistent(false)), so the one copy on flash is the settings store's. `status` shows the
// state in full and the OLED's second line shows `up()` as one word; `wifi` scans.
//
// The board announces itself to the network as `meshmaster-` and the last four hex digits of its
// station MAC (src/net/Hostname.h, task p1.22-74), and `status` prints the name beside the address
// - so two boards on one network are two names in a router's lease list, and a reservation is made
// by the address shown there. Neither is settable: the name follows the chip.

#pragma once

#include <Stream.h>

#include <cstddef>
#include <cstdint>

#include "net/Hostname.h"
#include "net/Link.h"
#include "settings/Store.h"

namespace mm {

class WifiLink final : public Link {
 public:
  enum class State : uint8_t {
    Off,         // wifi.ssid is unset
    Connecting,  // an attempt is running
    Connected,
    Waiting,     // between attempts, backing off
    Stopped,     // wifi.ssid is set and WiFi is deliberately not running: the cable carries
  };

  void begin(SettingsStore& settings);
  void loop();

  // After `set wifi.*`: drop the link and start over with the new values.
  void reconfigure();

  // **The fallback, started and stopped by the choice** (src/net/LinkChoice.h, task p1.28-83). On
  // a board with a cable WiFi runs only while the cable cannot carry, so that one interface is up
  // at a time and there is one route; on a board with no cable nothing ever calls these and WiFi
  // is what it always was. `stop()` is **not** a drop (src/net/Link.h): the link did not fall, it
  // was put down, so `drops()` keeps meaning connections that fell under this board.
  void start();
  void stop();
  // Whether the WiFi driver itself is running - the station in `WIFI_STA`, its netif made, its
  // buffers and its task allocated and the radio on. On a board with one network port this is
  // true from `begin()` for ever; on a board with a cable it follows `start()` and `stop()`, and
  // `wifi` turns it on and off again around a scan. `status` says so in words.
  bool driverRunning() const { return driverOn_; }
  // Whether WiFi is wanted and has somewhere to go: `wifi.ssid` is set and `stop()` is not in
  // force. `configured()` is the key alone, which is what the choice asks.
  bool running() const { return state_ != State::Off && state_ != State::Stopped; }
  bool configured() const { return ssid_[0] != '\0'; }

  State state() const { return state_; }
  bool up() const override { return state_ == State::Connected; }

  // True once for every new connection - the edge the clock and the server client act on.
  bool takeConnectedEdge() override;

  // How many WiFi links there have been, and how many dropped. The heartbeat's `wifiReconnects`
  // is one less than the count the *carrying* link keeps of links of every kind
  // (src/net/Link.h), which these two are added to while WiFi is the link that carries.
  uint32_t connects() const override { return connects_; }
  uint32_t drops() const override { return drops_; }

  // This board's station address, and the name it announces to the network: `aa:bb:cc:dd:ee:ff`
  // and `meshmaster-eeff` (src/net/Hostname.h, task p1.22-74). Both are the chip's - nothing
  // stores them and nothing sets them - and both are read once in `begin()`, so they are the same
  // words whether the link is up or not. `unknown` is the eFuse read having failed, which is the
  // one case where the framework's own name stands instead.
  const char* macText() const { return macText_; }
  const char* hostname() const { return hostname_; }

  // One line for `status`, e.g. "connected to Twinoak, 192.168.1.20, rssi -61 dBm (1 connects,
  // 0 drops), mac 34:85:18:1a:2b:3c, name meshmaster-2b3c".
  void describe(char* out, size_t cap) const override;

  // `wifi`: a blocking scan (a few seconds), one line per network, then the state.
  void scan(Stream& out);

 private:
  void startAttempt();
  void scheduleRetry();
  // The driver, on and off, both idempotent. WifiLink.cpp says which call the pinned core gives
  // for the stop and what it leaves allocated (task p1.31-91).
  void startDriver();
  void stopDriver();
  // Reads the station MAC out of the eFuse and hands the framework the name built from it. Called
  // from `begin()` **before** `WiFi.mode(WIFI_STA)`, which is the one call that gives the name to
  // the station's netif and so to the DHCP request; WifiLink.cpp says why, at length.
  void nameThisBoard();

  SettingsStore* settings_ = nullptr;
  State state_ = State::Off;
  char ssid_[33] = {0};
  char macText_[kMacTextCap] = {0};
  char hostname_[kHostnameCap] = {0};
  uint32_t attemptStartedAt_ = 0;
  uint32_t nextAttemptAt_ = 0;
  uint32_t backoffMs_ = 0;   // the sequence's step
  uint32_t waitMs_ = 0;      // what is actually waited: that step, jittered (agent/Backoff.h)
  uint32_t lastPoll_ = 0;
  uint16_t attempts_ = 0;
  uint16_t connects_ = 0;
  uint16_t drops_ = 0;
  // Whether WiFi is wanted at all. True on a board with no cable, for ever: nothing but
  // `start()`/`stop()` moves it, and only the choice on a board with two links calls those.
  bool wanted_ = true;
  // Whether the driver is running, which is not the same question as `wanted_`: `wifi` borrows it
  // for a scan on a board that wants no WiFi at all, and a board with one network port runs it
  // from boot whether `wifi.ssid` is set or not.
  bool driverOn_ = false;
  bool edge_ = false;
};

}  // namespace mm
