// The core's network events, started at boot and not by the WiFi driver (task p1.35-100).
//
// Exit node 11, a ThinkNode M7 on PoE, took v0.7.16 on 18 December 2026 and gave it back: its
// update journal says `rolling-back: restarted during the trial (Panic / exception reset)` eleven
// seconds after the switch, and nobody can reach that board with a cable to read the panic. What
// there is, is the code.
//
// Since task p1.31-91 a board whose cable carries from boot never calls `WiFi.mode(WIFI_STA)`, so
// the Arduino core's `wifiLowLevelInit()` never runs, so `tcpipInit()` never runs, so
// `_start_network_event_task()` never makes `_arduino_event_group`. The uplink's
// `WiFiClientSecure::connect(const char* host, ...)` resolves the server's name with
// `WiFi.hostByName()`, whose `wifi_dns_found_callback()` sets a bit on that group **with no null
// check** - where the four accessors beside it all have one. On a board with no group that is an
// assert in `xEventGroupSetBits`, at the first server call. The report of this task quotes every
// one of those lines with its file and number, read at the pinned core (2.0.17).
//
// The cure is one call, `tcpipInit()` in `WifiLink::begin()`, **outside** the `if (wanted_)` that
// guards the driver - so that a boot is 0.7.15's with the WiFi driver alone left out. This file
// is the rail that keeps it there. `src/net/WifiLink.cpp` cannot be compiled on a host - it is
// `<Arduino.h>`, `<WiFi.h>` and `<esp_mac.h>` from its first lines - so the rail reads the source,
// in the shape test/test_observer's `Rails` tests, test/test_wifi_driver and test/test_loop_stack
// read one. Move the call inside the guard and
// `TheCoresNetworkEvents.AreStartedOutsideTheGuardThatHoldsTheDriver` goes red.
//
// What a session cannot check at all is the board. That is the report's *Not verified here*: an
// M7 on a cable taking this firmware and living through its ten minutes of trial.

#include <gtest/gtest.h>

#include <cstring>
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
// test/test_wifi_driver, test/test_hostname and test/test_loop_stack read one. Empty when there is
// no such function, which every caller asserts on: a renamed function must not quietly pass.
std::string functionBody(const std::string& text, const std::string& signature) {
  const size_t at = text.find(signature);
  if (at == std::string::npos) return std::string();
  const size_t end = text.find("\n}\n", at);
  return end == std::string::npos ? text.substr(at) : text.substr(at, end - at);
}

// The same text with every `//` comment taken out, so that braces and words in the prose above a
// line are not read as code. There is no `/* */` comment and no brace inside a string literal in
// the function this file reads; both would need more than this, and a rail that needed more than
// this would be reading the wrong thing.
std::string withoutComments(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  size_t at = 0;
  while (at < text.size()) {
    const size_t line = text.find('\n', at);
    const std::string one = text.substr(at, line == std::string::npos ? std::string::npos : line - at);
    const size_t comment = one.find("//");
    out += comment == std::string::npos ? one : one.substr(0, comment);
    out += '\n';
    if (line == std::string::npos) break;
    at = line + 1;
  }
  return out;
}

// How deeply nested a position is inside a function body, counting from the body's own opening
// brace. A statement written directly in the body is at 1; one inside an `if (...) {` is at 2. It
// is **depth** and not *order* that says a call is outside a guard: a call written before the
// guard but inside some other `if` of its own would pass an ordering test and still not run on
// every board.
int depthAt(const std::string& bodyWithoutComments, size_t at) {
  int depth = 0;
  for (size_t i = 0; i < at && i < bodyWithoutComments.size(); i++) {
    if (bodyWithoutComments[i] == '{') depth++;
    if (bodyWithoutComments[i] == '}') depth--;
  }
  return depth;
}

std::string wifiLinkCpp() { return fileText("src/net/WifiLink.cpp"); }
std::string mainCpp() { return fileText("src/main.cpp"); }

const char* kBeginSignature = "\nvoid WifiLink::begin(SettingsStore& settings) {";

}  // namespace

// ---- the call, and where it is -----------------------------------------------------------------

// **The rail.** The call is in `begin()`, it is at the body's own depth and not inside any
// condition, and the `if (wanted_)` that holds the driver is *under* it. Move it inside that guard
// and this is the test that says so.
TEST(TheCoresNetworkEvents, AreStartedOutsideTheGuardThatHoldsTheDriver) {
  const std::string cpp = wifiLinkCpp();
  ASSERT_FALSE(cpp.empty()) << "src/net/WifiLink.cpp could not be read";

  // The core declares `tcpipInit()` in no header of its own; this file declares it, as the core's
  // own libraries/Ethernet/src/ETH.cpp does beside its two calls.
  EXPECT_EQ(1u, occurrences(cpp, "extern bool tcpipInit();"))
      << "src/net/WifiLink.cpp no longer declares the core's tcpipInit(), which is in no header of the core";

  const std::string begin = withoutComments(functionBody(cpp, kBeginSignature));
  ASSERT_FALSE(begin.empty()) << "src/net/WifiLink.cpp has no WifiLink::begin(SettingsStore&)";

  const size_t call = begin.find("tcpipInit()");
  const size_t guard = begin.find("if (wanted_) {");
  ASSERT_NE(std::string::npos, call)
      << "begin() no longer starts the core's network layer. Without it a board whose cable carries from boot has no "
         "_arduino_event_group, and the first name WiFi.hostByName() looks up for the uplink panics it in "
         "xEventGroupSetBits - which is what rolled v0.7.16 back off exit node 11 on 18 December 2026";
  ASSERT_NE(std::string::npos, guard) << "begin() no longer guards the driver with `if (wanted_) {`";

  EXPECT_LT(call, guard)
      << "the core's network layer has to be started before the driver's guard, not after it: a board whose cable "
         "carries never enters that guard at all";
  EXPECT_EQ(1, depthAt(begin, call))
      << "the call is nested inside something. It must run on every board and in every boot - a cabled M7 included - "
         "so it belongs at the top level of begin() and under no condition of its own";
  EXPECT_EQ(2, depthAt(begin, guard + std::strlen("if (wanted_) {")))
      << "the guard is not where it was, so `depth 1` above no longer means `outside the guard`";
}

// One call, in one place: nothing else of this firmware starts the core's network layer, and
// nothing else needs to.
TEST(TheCoresNetworkEvents, AreStartedInExactlyOnePlace) {
  int found = 0;
  std::vector<std::string> hits;
  for (const char* dir : {"src", "lib"}) {
    const fs::path d = fs::path(PROJECT_DIR) / dir;
    if (!fs::is_directory(d)) continue;
    for (const auto& item : fs::recursive_directory_iterator(d)) {
      if (!item.is_regular_file()) continue;
      found++;
      const std::string as = fs::relative(item.path(), fs::path(PROJECT_DIR)).generic_string();
      const std::string text = withoutComments(fileText(as));
      if (text.find("tcpipInit()") != std::string::npos) hits.push_back(as);
    }
  }
  EXPECT_GT(found, 20) << "the walk found almost nothing - is PROJECT_DIR " << PROJECT_DIR << " right?";
  EXPECT_EQ(std::vector<std::string>{"src/net/WifiLink.cpp"}, hits)
      << "one call in one place: WifiLink::begin() starts the core's network layer for the whole firmware";
}

// ---- a Heltec's boot is what it was -------------------------------------------------------------
//
// On a board with one network port `wanted_` is true for ever, so `WiFi.mode(WIFI_STA)` runs and
// reaches `tcpipInit()` itself through `wifiLowLevelInit()`. The call added above sits in the one
// place where that makes no difference at all: immediately before the mode, which is where the
// core would have reached it, and after every other WiFi call `begin()` makes. So the WiFi-side
// calls of such a board, and their order, are untouched - and `tcpipInit()`'s own body runs once,
// at the same moment of the boot, because it is idempotent.
TEST(AHeltecsBoot, MakesTheSameWifiCallsInTheSameOrder) {
  const std::string begin = withoutComments(functionBody(wifiLinkCpp(), kBeginSignature));
  ASSERT_FALSE(begin.empty());

  size_t previous = 0;
  for (const char* call : {
           "WiFi.persistent(false);",
           "WiFi.setAutoReconnect(false);",
           "nameThisBoard();",
           "WiFi.setSleep(false);",
           "tcpipInit()",
           "WiFi.mode(WIFI_STA);",
       }) {
    const size_t at = begin.find(call);
    ASSERT_NE(std::string::npos, at) << call << " is gone from begin()";
    EXPECT_LT(previous, at) << call << " is out of order; a Heltec's boot has to be the boot it was";
    previous = at;
  }
  // And nothing of the WiFi side was added between the new call and the mode it used to hide in.
  const size_t call = begin.find("tcpipInit()");
  const size_t mode = begin.find("WiFi.mode(WIFI_STA);");
  EXPECT_EQ(0u, occurrences(begin.substr(call, mode - call), "WiFi."))
      << "the call goes immediately before the mode, which is where the core itself reached it";
}

// ---- src/main.cpp reaches it in time ------------------------------------------------------------

// `begin()` is the place, so `setup()` is what has to reach it before anything can look a name up:
// before the cable is started, and before the uplink exists at all.
TEST(Setup, StartsTheLinkBeforeTheCableAndBeforeTheAgent) {
  const std::string main = mainCpp();
  ASSERT_FALSE(main.empty()) << "src/main.cpp could not be read";
  // Without the comments: a line of prose in setup() names `agent.begin()` long before the call
  // itself, and a rail that read it would be reading the wrong offset.
  const std::string setup = withoutComments(functionBody(main, "\nvoid setup() {"));
  ASSERT_FALSE(setup.empty()) << "src/main.cpp has no setup()";

  const size_t wifi = setup.find("wifi.begin(settings);");
  const size_t eth = setup.find("eth.begin(wifi.hostname());");
  const size_t server = setup.find("server.begin(");
  const size_t agent = setup.find("agent.begin(");
  ASSERT_NE(std::string::npos, wifi) << "setup() never starts the WiFi link, which is where tcpipInit() is called";
  ASSERT_NE(std::string::npos, eth) << "setup() never starts the cable";
  ASSERT_NE(std::string::npos, server) << "setup() never starts the uplink";
  ASSERT_NE(std::string::npos, agent) << "setup() never starts the agent";

  EXPECT_LT(wifi, eth) << "the core's network events are started in wifi.begin(), and the cable's own netif and "
                          "handlers come up after them - which is the order v0.7.15 had";
  EXPECT_LT(wifi, server) << "the uplink is made after the layer it resolves names through";
  EXPECT_LT(wifi, agent) << "and so is the agent whose first heartbeat is the call that panicked";
}

// ---- the one client that resolves a name --------------------------------------------------------

// Deliverable 3's list, as a rail: of everything above the network, the **uplink** is the one thing
// that reaches the Arduino core's own name resolver. `WiFiClientSecure::connect(const char* host,
// ...)` calls `WiFi.hostByName()`, and the update's fetch goes through this same client
// (agent/IUplink.h). The clock's `configTzTime()` resolves the pool with lwIP's own
// `dns_gethostbyname` and lwIP's own callback, and the observer's esp-mqtt resolves the broker
// through esp-tls and `getaddrinfo`; neither can touch `_arduino_event_group`, which is a `static`
// of one translation unit of the core. So a second TLS client made somewhere else is a second thing
// to check against this task's reading, and this test is where it is noticed.
TEST(TheUplink, IsTheOnePlaceThatOpensATlsClientToAName) {
  std::vector<std::string> hits;
  for (const char* dir : {"src", "lib"}) {
    const fs::path d = fs::path(PROJECT_DIR) / dir;
    if (!fs::is_directory(d)) continue;
    for (const auto& item : fs::recursive_directory_iterator(d)) {
      if (!item.is_regular_file()) continue;
      const std::string as = fs::relative(item.path(), fs::path(PROJECT_DIR)).generic_string();
      const std::string text = withoutComments(fileText(as));
      if (text.find("new WiFiClientSecure(") != std::string::npos) hits.push_back(as);
      if (text.find("WiFi.hostByName(") != std::string::npos) hits.push_back(as + " (hostByName)");
    }
  }
  EXPECT_EQ(std::vector<std::string>{"src/agent/AgentClient.cpp"}, hits)
      << "a second place opens a TLS client, or looks a name up through the Arduino core. Both need the core's "
         "_arduino_event_group to exist, which only WifiLink::begin()'s tcpipInit() makes on a board whose WiFi "
         "driver never starts (task p1.35-100's report, deliverable 3)";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
