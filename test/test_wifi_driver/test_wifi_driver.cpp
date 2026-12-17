// The WiFi driver, off while the cable carries (task p1.31-91).
//
// Thomas, 16 December 2026, for the owner of a ThinkNode M7 on PoE: *"He also requested that the
// M7 disables wifi and ble when ethernet is connected"*. WiFi was never **joined** while the cable
// carried - src/net/LinkChoice.h has said so since task p1.28-83 and test/test_link drives every
// row of that rule - but the driver itself was put in station mode at every boot with sleep off,
// and `stop()` only disconnected. So the radio was on, joined to nothing, on a board that has a
// cable and on one with no `wifi.ssid` at all.
//
// **Where the proof of each half is.** *When* WiFi is wanted is the choice's, and test/test_link
// drives it with a stand-in that counts `start()` and `stop()` - that file is not edited by this
// task, and the first test below names the rows of it that are this task's acceptance criterion,
// so that a rename or a deletion there fails here too. *What* `start()` and `stop()` now do is
// src/net/WifiLink.cpp's, and that file cannot be compiled on a host: it is `<Arduino.h>`,
// `<WiFi.h>` and `<esp_mac.h>` from its first lines. So the rest of this file reads it, in the
// shape test/test_hostname reads the same file for where the board's name is handed over and
// test/test_loop_stack reads src/main.cpp: a rail with a test rather than a promise.
//
// What a session cannot check at all is what the board then draws and how warm it runs. That is
// the report's *Not verified here*, and it needs a meter on the PoE port.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef PROJECT_DIR
#error "PROJECT_DIR must be defined; platformio.ini's [env:native] does it"
#endif

namespace {

namespace fs = std::filesystem;

std::string fileText(const std::string& relative) {
  std::ifstream in(fs::path(PROJECT_DIR) / relative, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

size_t occurrences(const std::string& haystack, const std::string& needle) {
  size_t n = 0;
  for (size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, at + 1)) n++;
  return n;
}

// One function of a source file, from its signature to the closing brace in the first column, as
// test/test_hostname and test/test_loop_stack read one. Empty when there is no such function,
// which every caller asserts on: a renamed function must not quietly pass these tests.
std::string functionBody(const std::string& text, const std::string& signature) {
  const size_t at = text.find(signature);
  if (at == std::string::npos) return std::string();
  const size_t end = text.find("\n}\n", at);
  return end == std::string::npos ? text.substr(at) : text.substr(at, end - at);
}

// Whether a position in src/main.cpp is inside the true branch of an
// `#ifdef MESHMASTER_ETH_CH390` - which is what *no line of this runs on a board without a cable
// port* means in a file that is compiled for all three boards. The last of the guard, an
// `#endif` and an `#else` before the position has to be the guard itself.
bool insideTheCableGuard(const std::string& text, size_t at) {
  if (at == std::string::npos) return false;
  const std::string head = text.substr(0, at);
  const size_t guard = head.rfind("#ifdef MESHMASTER_ETH_CH390");
  if (guard == std::string::npos) return false;
  const size_t closed = head.rfind("#endif");
  const size_t other = head.rfind("\n#else");
  if (closed != std::string::npos && closed > guard) return false;
  if (other != std::string::npos && other > guard) return false;
  return true;
}

std::string wifiLinkCpp() { return fileText("src/net/WifiLink.cpp"); }
std::string wifiLinkH() { return fileText("src/net/WifiLink.h"); }
std::string mainCpp() { return fileText("src/main.cpp"); }

}  // namespace

// ---- when: the choice's, and test/test_link's ------------------------------------------------

// The acceptance criterion of the task is *behind the seam the link's tests use*: the rule is
// driven there with a stand-in that counts the starts and the stops, and the three rows below are
// the three the criterion names. This task does not edit that file; it changes what a start and a
// stop **do**, so those rows now say the driver and not merely the join.
TEST(TheDriver, TheRowsThatSayWhenAreTestLinksAndThatFileIsNotEdited) {
  const std::string link = fileText("test/test_link/test_link.cpp");
  ASSERT_FALSE(link.empty()) << "test/test_link/test_link.cpp could not be read";
  for (const char* row : {
           // no start while the cable carries from boot
           "TEST(TheChoice, ACableUpAtBootCarriesAndWifiIsNeverStarted)",
           "TEST(TheChoice, WifiIsNeverStartedWhileTheCableCarriesWhateverTheCableDidBefore)",
           // a start when the cable loses its address, past the rule's wait
           "TEST(TheChoice, ALinkWithNoAddressIsWaitedForAndThenWifiStarts)",
           "TEST(TheChoice, AnAddressLostWithTheLinkStillUpIsWaitedForTheSameWay)",
           // and a stop when it carries again, past the hold
           "TEST(TheChoice, TheCableBackStopsWifiAfterTheHoldAndNotBefore)",
       }) {
    EXPECT_EQ(1u, occurrences(link, row)) << row << " is the row this task's first criterion rests on";
  }
  // And the rule itself, which this task does not touch either.
  const std::string rule = fileText("src/net/LinkChoice.h");
  ASSERT_FALSE(rule.empty());
  EXPECT_NE(std::string::npos, rule.find("constexpr uint32_t kCableAddressWaitMs = 30000;"));
  EXPECT_NE(std::string::npos, rule.find("constexpr uint32_t kCableHoldMs = 10000;"));
}

// ---- what a start and a stop do ---------------------------------------------------------------

TEST(TheDriver, IsNotStartedAtBootOnABoardWithACable) {
  const std::string main = mainCpp();
  ASSERT_FALSE(main.empty()) << "src/main.cpp could not be read";
  const std::string setup = functionBody(main, "\nvoid setup() {");
  ASSERT_FALSE(setup.empty()) << "src/main.cpp has no setup()";

  // The cable gets the first word: `stop()` before `begin()`, and only on a board with a port.
  const size_t stopped = setup.find("wifi.stop();");
  const size_t begun = setup.find("wifi.begin(settings);");
  ASSERT_NE(std::string::npos, stopped) << "setup() no longer puts the fallback down before it starts it";
  ASSERT_NE(std::string::npos, begun) << "setup() never starts the WiFi link";
  EXPECT_LT(stopped, begun) << "the stop has to come first, or begin() starts a driver the cable did not want";
  EXPECT_EQ(2u, occurrences(main, "wifi.stop();"))
      << "two places and no third: the choice's, and this one in setup() before the driver could come up";
  EXPECT_TRUE(insideTheCableGuard(setup, stopped))
      << "a board with no cable port must not take this line: there `wanted_` is true for ever and the driver comes "
         "up in begin() as it always did";

  // And begin() starts the driver only when WiFi is wanted at all.
  const std::string begin = functionBody(wifiLinkCpp(), "\nvoid WifiLink::begin(SettingsStore& settings) {");
  ASSERT_FALSE(begin.empty()) << "src/net/WifiLink.cpp has no WifiLink::begin(SettingsStore&)";
  const size_t guard = begin.find("if (wanted_) {");
  const size_t mode = begin.find("WiFi.mode(WIFI_STA);");
  ASSERT_NE(std::string::npos, guard) << "begin() starts the station unconditionally again";
  ASSERT_NE(std::string::npos, mode) << "begin() does not set the station mode at all";
  EXPECT_LT(guard, mode) << "the mode is set inside the guard, so a board whose cable carries starts nothing";
  EXPECT_NE(std::string::npos, begin.find("driverOn_ = true;", mode)) << "and begin() records that it did";
}

TEST(TheDriver, IsStartedWhenTheChoiceFirstWantsWifi) {
  const std::string start = functionBody(wifiLinkCpp(), "\nvoid WifiLink::start() {");
  ASSERT_FALSE(start.empty()) << "src/net/WifiLink.cpp has no WifiLink::start()";
  const size_t driver = start.find("startDriver();");
  const size_t joined = start.find("reconfigure();");
  ASSERT_NE(std::string::npos, driver) << "start() no longer starts the driver";
  ASSERT_NE(std::string::npos, joined) << "start() no longer re-reads the keys and joins";
  EXPECT_LT(driver, joined) << "the driver first: reconfigure() joins, and a join needs a station";
  EXPECT_NE(std::string::npos, start.find("wanted_ = true;"));
}

TEST(TheDriver, IsStoppedAndNotMerelyDisconnectedWhenTheChoiceNoLongerWantsIt) {
  const std::string cpp = wifiLinkCpp();
  const std::string stop = functionBody(cpp, "\nvoid WifiLink::stop() {");
  ASSERT_FALSE(stop.empty()) << "src/net/WifiLink.cpp has no WifiLink::stop()";
  EXPECT_NE(std::string::npos, stop.find("wanted_ = false;"));
  // Both ways out of stop() turn the driver off: the one that had a link to drop, and the one
  // that had none - a board with no `wifi.ssid`, whose driver was running all the same.
  EXPECT_EQ(2u, occurrences(stop, "stopDriver();"))
      << "every path out of stop() has to turn the driver off, including the early return for a board that never "
         "joined anything";
  EXPECT_NE(std::string::npos, stop.find("WiFi.disconnect(false, false);"));
  // And the old promise that made this task necessary is gone.
  EXPECT_EQ(std::string::npos, cpp.find("the station stays in STA mode"))
      << "it does not: stopDriver() takes it out of STA mode, which is the whole of this task";

  const std::string stopDriver = functionBody(cpp, "\nvoid WifiLink::stopDriver() {");
  ASSERT_FALSE(stopDriver.empty()) << "src/net/WifiLink.cpp has no WifiLink::stopDriver()";
  EXPECT_NE(std::string::npos, stopDriver.find("WiFi.mode(WIFI_OFF);"))
      << "WIFI_OFF is the call the pinned Arduino core gives for a stop: esp_wifi_stop() and then esp_wifi_deinit()";
  EXPECT_NE(std::string::npos, stopDriver.find("driverOn_ = false;"));
  EXPECT_NE(std::string::npos, stopDriver.find("if (!driverOn_) return;")) << "and it is idempotent";
}

TEST(TheDriver, IsStartedWithTheBoardsOwnNameEveryTime) {
  const std::string startDriver = functionBody(wifiLinkCpp(), "\nvoid WifiLink::startDriver() {");
  ASSERT_FALSE(startDriver.empty()) << "src/net/WifiLink.cpp has no WifiLink::startDriver()";
  EXPECT_NE(std::string::npos, startDriver.find("if (driverOn_) return;")) << "idempotent";
  const size_t named = startDriver.find("WiFi.setHostname(hostname_);");
  const size_t mode = startDriver.find("WiFi.mode(WIFI_STA);");
  ASSERT_NE(std::string::npos, named) << "the name is not handed over before this start";
  ASSERT_NE(std::string::npos, mode) << "startDriver() does not set the station mode";
  EXPECT_LT(named, mode) << "WIFI_OFF -> WIFI_STA is a change of mode, and a change of mode is what pushes the name "
                            "onto the station's netif and so onto the DHCP request";
  EXPECT_NE(std::string::npos, startDriver.find("driverOn_ = true;"));
}

// The address the name is built from is read from the eFuse, which needs no driver at all - that
// is test/test_hostname's `esp_read_mac(mac, ESP_MAC_WIFI_STA)`, and it is why a board whose
// driver never starts still prints its address and its name on every line of `status`.
TEST(TheDriver, TheStationsAddressIsReadWithoutStartingIt) {
  const std::string cpp = wifiLinkCpp();
  const std::string named = functionBody(cpp, "\nvoid WifiLink::nameThisBoard() {");
  ASSERT_FALSE(named.empty()) << "src/net/WifiLink.cpp has no WifiLink::nameThisBoard()";
  EXPECT_NE(std::string::npos, named.find("esp_read_mac(mac, ESP_MAC_WIFI_STA)"));
  EXPECT_EQ(std::string::npos, named.find("WiFi.macAddress("))
      << "that one goes through esp_wifi_get_mac(), which has nothing to answer with while the driver is down";
  // And it is called before anything could have started the driver.
  const std::string begin = functionBody(cpp, "\nvoid WifiLink::begin(SettingsStore& settings) {");
  ASSERT_FALSE(begin.empty());
  EXPECT_LT(begin.find("nameThisBoard();"), begin.find("WiFi.mode(WIFI_STA);"));
}

// ---- `wifi`, on a board whose driver is off ----------------------------------------------------

TEST(WifiTheCommand, StartsTheDriverScansStopsItAgainAndSaysSoInOneLine) {
  const std::string scan = functionBody(wifiLinkCpp(), "\nvoid WifiLink::scan(Stream& out) {");
  ASSERT_FALSE(scan.empty()) << "src/net/WifiLink.cpp has no WifiLink::scan(Stream&)";

  const size_t borrowed = scan.find("const bool borrowed = !driverOn_;");
  const size_t started = scan.find("if (borrowed) startDriver();");
  const size_t scanned = scan.find("WiFi.scanNetworks(false, false)");
  const size_t given = scan.find("if (borrowed) stopDriver();");
  ASSERT_NE(std::string::npos, borrowed) << "scan() no longer asks whether the driver was off";
  ASSERT_NE(std::string::npos, started) << "scan() does not start a driver that was off, so the scan would fail";
  ASSERT_NE(std::string::npos, scanned) << "scan() does not scan";
  ASSERT_NE(std::string::npos, given) << "scan() does not give the driver back, so `wifi` would leave it running";
  EXPECT_LT(borrowed, started);
  EXPECT_LT(started, scanned);
  EXPECT_LT(scanned, given) << "the driver is given back after the scan and not before it";

  // One line that says it did, and exactly one.
  EXPECT_EQ(1u, occurrences(scan, "the driver was off, so it was started for this scan and stopped again"))
      << "one line, in the task's words";
  // It is printed after the stop, so the state line under it is the state the board is left in.
  EXPECT_LT(given, scan.find("the driver was off, so it was started for this scan and stopped again"));
}

TEST(WifiTheCommand, LeavesTheDriverExactlyAsItFoundIt) {
  const std::string scan = functionBody(wifiLinkCpp(), "\nvoid WifiLink::scan(Stream& out) {");
  ASSERT_FALSE(scan.empty());
  // The start and the stop are both under the same one flag, so a driver that was running is left
  // running and a driver that was off is left off: there is no third outcome.
  EXPECT_EQ(1u, occurrences(scan, "if (borrowed) startDriver();"));
  EXPECT_EQ(1u, occurrences(scan, "if (borrowed) stopDriver();"));
  EXPECT_EQ(0u, occurrences(scan, "startDriver();") - occurrences(scan, "if (borrowed) startDriver();"))
      << "nothing else in scan() starts the driver";
  EXPECT_EQ(0u, occurrences(scan, "stopDriver();") - occurrences(scan, "if (borrowed) stopDriver();"))
      << "nor stops it";
  // And the link's own state machine is not touched: `wifi` is a scan, not a join and not a drop.
  EXPECT_EQ(std::string::npos, scan.find("state_ =")) << "scan() must not move the link's state";
  EXPECT_EQ(std::string::npos, scan.find("wanted_ =")) << "nor what the choice wants";
  EXPECT_EQ(std::string::npos, scan.find("WiFi.begin(")) << "nor join anything";
}

// ---- `status` ----------------------------------------------------------------------------------

TEST(TheStatusLine, SaysOffBecauseTheCableCarriesOrOffBecauseNoNetworkIsSet) {
  const std::string describe = functionBody(wifiLinkCpp(), "\nvoid WifiLink::describe(char* out, size_t cap) const {");
  ASSERT_FALSE(describe.empty()) << "src/net/WifiLink.cpp has no WifiLink::describe()";

  // Off because the cable carries.
  EXPECT_NE(std::string::npos,
            describe.find("\"off, the cable carries; %s is the fallback and the driver is stopped (%u connects, %u drops)\""))
      << "the words of docs/console.md";
  // Off because no network is set - and on a board with one network port, where the driver does
  // run, that line is word for word what it was before this task (README.md, docs/field.md).
  EXPECT_NE(std::string::npos, describe.find("\"off, wifi.ssid is unset%s\""));
  EXPECT_NE(std::string::npos, describe.find("driverOn_ ? \"\" : \" and the driver is stopped\""))
      << "the clause is only added when the driver really is stopped";

  // The five states, and the one suffix after them, as test/test_hostname requires.
  EXPECT_EQ(5u, occurrences(describe, "case State::"));
  EXPECT_EQ(1u, occurrences(describe, ", mac %s, name %s"));
}

// ---- a board without a cable port ----------------------------------------------------------------

TEST(ABoardWithoutACablePort, TakesNoLineOfThis) {
  const std::string main = mainCpp();
  ASSERT_FALSE(main.empty());
  // `start()` and `stop()` are called from two places and both are the cable's (task p1.28-83's
  // own rail says the choice calls them; this one says nothing else can).
  EXPECT_EQ(1u, occurrences(main, "wifi.start();")) << "the choice's, and nothing else starts WiFi";
  EXPECT_EQ(2u, occurrences(main, "wifi.stop();")) << "the choice's and setup()'s, and nothing else stops it";
  EXPECT_TRUE(insideTheCableGuard(main, main.find("wifi.start();")));
  for (size_t at = main.find("wifi.stop();"); at != std::string::npos; at = main.find("wifi.stop();", at + 1)) {
    EXPECT_TRUE(insideTheCableGuard(main, at)) << "a stop at offset " << at << " is outside the cable's guard";
  }
  EXPECT_TRUE(insideTheCableGuard(main, main.find("void chooseTheLink() {")))
      << "the whole of the board's half of the choice is in the M7's image and no other";
  EXPECT_TRUE(insideTheCableGuard(main, main.find("chooseTheLink();")))
      << "and so is the one call of it in loop()";

  // So `wanted_` is true for ever on such a board, and the driver comes up in begin() and is
  // never stopped. That initialiser is the whole of it.
  const std::string header = wifiLinkH();
  ASSERT_FALSE(header.empty()) << "src/net/WifiLink.h could not be read";
  EXPECT_NE(std::string::npos, header.find("bool wanted_ = true;"));
  EXPECT_NE(std::string::npos, header.find("bool driverOn_ = false;"));
  EXPECT_NE(std::string::npos, header.find("bool driverRunning() const { return driverOn_; }"));
}

// ---- Bluetooth: nothing starts it, on any board ---------------------------------------------------

// The other half of what the M7's owner asked - *"disables wifi and ble when ethernet is
// connected"* - is that there is nothing to disable. Pile 1.32's task 92 measured what having it
// in the build costs (4 bytes of static RAM) and this task changes nothing about it; what is
// worth a rail is that no file of ours starts the controller, on any board, so that the answer
// given to him stays true.
TEST(Bluetooth, IsStartedByNothingOfOurs) {
  int scanned = 0;
  std::vector<std::string> hits;
  for (const char* dir : {"src", "lib"}) {
    const fs::path d = fs::path(PROJECT_DIR) / dir;
    if (!fs::is_directory(d)) continue;
    for (const auto& item : fs::recursive_directory_iterator(d)) {
      if (!item.is_regular_file()) continue;
      scanned++;
      const std::string as = fs::relative(item.path(), fs::path(PROJECT_DIR)).generic_string();
      std::ifstream in(item.path(), std::ios::binary);
      std::string line;
      int n = 0;
      while (std::getline(in, line)) {
        n++;
        for (const char* call : {"esp_bt_controller_init", "esp_bt_controller_enable", "esp_bluedroid_init",
                                 "esp_nimble_hci_init", "nimble_port_init", "BLEDevice::init", "btStart(",
                                 "include <BLEDevice.h>", "include <NimBLEDevice.h>", "include \"BluetoothSerial.h\""}) {
          if (line.find(call) == std::string::npos) continue;
          hits.push_back(as + ":" + std::to_string(n) + ": " + call);
        }
      }
    }
  }
  EXPECT_GT(scanned, 20) << "the walk found almost nothing - is PROJECT_DIR " << PROJECT_DIR << " right?";
  EXPECT_EQ(std::vector<std::string>{}, hits)
      << "a file of src/ or lib/ starts the Bluetooth controller. Nothing in this firmware uses Bluetooth on any "
         "board, which is the answer given on 16 December 2026 to the owner of a ThinkNode M7 who asked for it to be "
         "off on a cable; CONFIG_BT_ENABLED=y is left in sdkconfig.defaults and costs four bytes of static RAM "
         "(phase 1.32, task 92's report).";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
