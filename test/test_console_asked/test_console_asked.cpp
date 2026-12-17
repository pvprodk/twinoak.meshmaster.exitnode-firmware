// What this board answers when MeshMaster asks what its console would print (task p1.31-88).
//
// The provider is `src/console/Asked.h` and it is host-portable on purpose: the reports are behind
// one seam (`Printer`, which on a board is the very `ConsoleHost` functions the serial console
// calls), the clock is a function pointer and the capture is a buffer the caller lends. So every
// rule of the contract can be held here without a board:
//
//   the table      twelve rows, in the order the heartbeat offers them, and the ask matched
//                  against that same table - trimmed, then whole, by nothing cleverer
//   the refusals   every line of the task's list answered with one `error:` line, and **nothing
//                  run**: no `set`, no `erase confirm`, no `update slot`, no fetch, no apply, no
//                  scan and nothing on the air
//   one at a time  the same `id` is run once, and the result is kept and posted again until the
//                  server takes it, cannot find it or will not store it
//   `reboot`       answered first and done when the post was taken; a 404 restarts nothing, and an
//                  update in hand refuses it in a line
//   the output     the bytes the port would have printed, with `cut` and - for `dump` - the newest
//                  whole lines
//
// And the board's own half, which only a grep can hold: `src/main.cpp`'s printer calls the printing
// functions and nothing that writes, and `loop()` is where an ask is run.

#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <agent/ConfigReply.h>
#include <agent/Envelopes.h>

#include "console/Asked.h"
#include "settings/Keys.h"

#ifndef PROJECT_DIR
#error "PROJECT_DIR must be defined; platformio.ini's [env:native] does it"
#endif

namespace fs = std::filesystem;

namespace {

std::string readFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream all;
  all << in.rdbuf();
  return all.str();
}

// One function of src/main.cpp or of a class in it, from its signature to the closing brace in the
// column it opened at.
std::string functionBody(const std::string& text, const std::string& signature) {
  const size_t at = text.find(signature);
  if (at == std::string::npos) return "";
  const size_t end = text.find("\n  }", at);
  if (end == std::string::npos) return "";
  return text.substr(at, end - at);
}

// ---- the stand-in for the board --------------------------------------------------------------

// Where a report comes from in this suite: it writes the line the test asked for and counts what
// was called. **Nothing here writes anything** - there is nothing to write to - which is the point:
// what the test holds is that the provider calls `print` for a row and `reboot` for nothing but a
// taken `reboot`, and never anything else.
class FakePrinter : public mm::console::Printer {
 public:
  void print(int row, mm::TextOut& out) override {
    printed.push_back(row);
    if (longOutput > 0) {
      // A report of `longOutput` bytes in lines of 64, so that the cut can be read line by line.
      for (size_t written = 0; written < longOutput; written += 64) {
        char line[80];
        std::snprintf(line, sizeof line, "line %06u  %s", static_cast<unsigned>(written / 64),
                      "0123456789012345678901234567890123456789012345");
        out.println(line);
      }
      return;
    }
    if (row == static_cast<int>(mm::console::Row::Get)) {
      // The real thing: every key of this board's table through the one function the console's own
      // `get` goes through (`mm::describeEverySetting`), over a store with a secret in it.
      mm::describeEverySetting(out, &secret, [](void* ctx, const mm::KeyDef& key, char* value, size_t cap) -> size_t {
        const char* const* held = static_cast<const char* const*>(ctx);
        if (std::strcmp(key.name, "meshmaster.token") == 0 || std::strcmp(key.name, "wifi.pass") == 0 ||
            std::strcmp(key.name, "mqtt1.password") == 0 || std::strcmp(key.name, "mqtt2.password") == 0) {
          std::snprintf(value, cap, "%s", *held);
          return std::strlen(value);
        }
        value[0] = '\0';
        return 0;
      });
      return;
    }
    char line[64];
    std::snprintf(line, sizeof line, "%s       answered", mm::console::kAnswered[row]);
    out.println(line);
  }

  bool jobOpen() const override { return job; }
  const char* whyNoReboot() const override { return noReboot; }
  void reboot() override { reboots++; }

  std::vector<int> printed;
  bool job = false;
  const char* noReboot = nullptr;
  int reboots = 0;
  size_t longOutput = 0;
  const char* secret = "a-secret-nobody-may-read";
};

uint32_t g_epoch = 1766000000;  // 2025-12-17T...; any fixed moment
uint32_t theClock() { return g_epoch; }

// The provider, its printer and the capture a board lends it, in one object a test can make on the
// stack. The capture is `mm::console::kOutputCap` bytes, as the board's `callScratch()` is larger
// than that.
struct Board {
  Board() {
    mm::console::Asked::Seams seams;
    seams.printer = &printer;
    seams.epoch = &theClock;
    seams.capture = capture;
    seams.captureCap = sizeof capture;
    asked.begin(seams);
  }

  // One ask, from the reply to the result being ready: what a heartbeat and a pass of `loop()` do.
  void ask(long long id, const char* command) {
    mm::ConsoleAsk one;
    one.id = id;
    std::snprintf(one.command, sizeof one.command, "%s", command);
    asked.onConsoleAsk(one);
    asked.step();
  }

  // The body waiting to go, or "" when none waits.
  std::string body() {
    long long id = 0;
    const char* text = nullptr;
    size_t len = 0;
    if (!asked.resultToPost(id, text, len)) return "";
    return std::string(text, len);
  }

  long long waitingId() {
    long long id = 0;
    const char* text = nullptr;
    size_t len = 0;
    return asked.resultToPost(id, text, len) ? id : -1;
  }

  FakePrinter printer;
  mm::console::Asked asked;
  char capture[mm::console::kOutputCap] = {0};
};

// The `output` member of a result body, unescaped enough for a test to read: `\r`, `\n`, `\"` and
// `\\` are the only escapes a console report can produce.
std::string outputOf(const std::string& body) {
  const std::string key = "\"output\":\"";
  const size_t at = body.find(key);
  if (at == std::string::npos) return "";
  size_t i = at + key.size();
  std::string out;
  while (i < body.size() && body[i] != '"') {
    if (body[i] == '\\' && i + 1 < body.size()) {
      switch (body[i + 1]) {
        case 'r': out += '\r'; break;
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        default: out += body[i + 1]; break;
      }
      i += 2;
      continue;
    }
    out += body[i];
    i++;
  }
  return out;
}

bool cutOf(const std::string& body) { return body.find("\"cut\":true") != std::string::npos; }

// ---- the list the task refuses ---------------------------------------------------------------

// Deliverable 2's own list, word for word: every one of these is a line a person may type at the
// cable and **none of them is a line the server may ask for**. There is no special case for any of
// them anywhere - the rule is that they are not in the table.
const char* const kRefused[] = {
    "set log.level debug",
    "get log.level",
    "erase confirm",
    "update slot",
    "update fetch 1",
    "update apply",
    "update back",
    "wifi",
    "discover.scopes",
    "help",
    "",
    "status now",  // a row with anything after it
};

}  // namespace

// ---- the table ---------------------------------------------------------------------------------

TEST(TheTable, IsTheTwelveLinesTheContractNamesInTheOrderToOfferThem) {
  const char* const expected[] = {"status", "mesh",   "server", "jobs", "sessions",        "errors",
                                  "reboots", "dump",  "update", "get",  "get mqtt.status", "reboot"};
  ASSERT_EQ(mm::console::kRowCount, static_cast<int>(sizeof expected / sizeof expected[0]));
  for (int i = 0; i < mm::console::kRowCount; i++) {
    EXPECT_STREQ(expected[i], mm::console::kAnswered[i]) << "row " << i;
    EXPECT_LE(std::strlen(mm::console::kAnswered[i]), mm::kMaxConsoleCommandLen) << mm::console::kAnswered[i];
  }
  EXPECT_LE(mm::console::kRowCount, mm::kMaxConsoleCommands);
}

// The heartbeat's `commands` **is** that table: one list, read twice.
TEST(TheTable, IsWhatTheHeartbeatOffers) {
  Board board;
  mm::HeartbeatConsole member;
  ASSERT_TRUE(board.asked.describeConsole(member));
  ASSERT_EQ(member.commandCount, mm::console::kRowCount);
  EXPECT_EQ(member.commands, mm::console::kAnswered) << "the member is the table itself, not a copy";

  char body[512];
  mm::Heartbeat hb;
  hb.hasJobTypes = false;
  hb.hasBudget = false;
  hb.console = &member;
  const size_t n = mm::writeHeartbeat(hb, body, sizeof body);
  ASSERT_GT(n, 0u);
  EXPECT_NE(std::string(body).find(
                "\"console\":{\"commands\":[\"status\",\"mesh\",\"server\",\"jobs\",\"sessions\",\"errors\","
                "\"reboots\",\"dump\",\"update\",\"get\",\"get mqtt.status\",\"reboot\"]}"),
            std::string::npos)
      << body;
}

// A board with no seams at all answers nothing: no member, and so it is never asked.
TEST(TheTable, ABoardWithNoSeamsWritesNoMemberAtAll) {
  mm::console::Asked asked;
  mm::HeartbeatConsole member;
  EXPECT_FALSE(asked.describeConsole(member));
}

TEST(TheTable, AnAskIsMatchedWholeAfterTrimmingAndByNothingCleverer) {
  for (int i = 0; i < mm::console::kRowCount; i++) {
    EXPECT_EQ(i, mm::console::rowOf(mm::console::kAnswered[i]));
  }
  // Trimmed, both ends, spaces and tabs.
  EXPECT_EQ(static_cast<int>(mm::console::Row::Status), mm::console::rowOf("  status "));
  EXPECT_EQ(static_cast<int>(mm::console::Row::MqttStatus), mm::console::rowOf("\tget mqtt.status\t"));
  // And nothing cleverer: no prefix, no case folding, no extra word, no second space inside.
  EXPECT_EQ(-1, mm::console::rowOf("stat"));
  EXPECT_EQ(-1, mm::console::rowOf("STATUS"));
  EXPECT_EQ(-1, mm::console::rowOf("status now"));
  EXPECT_EQ(-1, mm::console::rowOf("get  mqtt.status"));
  EXPECT_EQ(-1, mm::console::rowOf(""));
  EXPECT_EQ(-1, mm::console::rowOf("   "));
  EXPECT_EQ(-1, mm::console::rowOf(nullptr));
}

// ---- every row prints, and writes nothing -------------------------------------------------------

TEST(EveryRow, PrintsWhatTheConsolePrintsAndWritesNothing) {
  for (int i = 0; i < mm::console::kRowCount; i++) {
    Board board;
    board.ask(31 + i, mm::console::kAnswered[i]);
    const std::string body = board.body();
    ASSERT_FALSE(body.empty()) << mm::console::kAnswered[i] << " answered nothing";
    EXPECT_FALSE(outputOf(body).empty()) << mm::console::kAnswered[i];
    EXPECT_NE(body.find("\"at\":\""), std::string::npos) << body;

    if (i == static_cast<int>(mm::console::Row::Reboot)) {
      // The one row that is not a report: one line, and nothing of the printer was called.
      EXPECT_EQ(outputOf(body), "restarting\r\n");
      EXPECT_TRUE(board.printer.printed.empty());
    } else {
      ASSERT_EQ(board.printer.printed.size(), 1u) << mm::console::kAnswered[i];
      EXPECT_EQ(board.printer.printed[0], i);
    }
    // Nothing restarted, nothing was asked to restart: the result has not been posted yet.
    EXPECT_EQ(board.printer.reboots, 0);
  }
}

// ---- the refusals -------------------------------------------------------------------------------

TEST(TheRefusals, EveryLineOfTheTasksListIsAnsweredErrorAndRunsNothing) {
  for (const char* line : kRefused) {
    Board board;
    board.ask(77, line);
    const std::string body = board.body();
    ASSERT_FALSE(body.empty()) << "[" << line << "] was not answered at all";
    const std::string output = outputOf(body);
    EXPECT_EQ(output.rfind("error:", 0), 0u) << "[" << line << "] -> " << output;
    EXPECT_TRUE(board.printer.printed.empty()) << "[" << line << "] ran a row";
    EXPECT_EQ(board.printer.reboots, 0) << "[" << line << "] restarted the board";
  }
}

// A refusal is **one** line, as a refusal on the console is.
TEST(TheRefusals, AreOneLine) {
  Board board;
  board.ask(77, "erase confirm");
  const std::string output = outputOf(board.body());
  EXPECT_EQ(output.find("\r\n"), output.size() - 2) << output;
}

// And the private key is refused like anything else off the list (task p1.31-90): it is on the cable
// and nowhere else, so there is no row for it here and nothing of it can be asked for.
TEST(TheRefusals, ThePrivateKeyIsNotALineThisBoardAnswersForTheServer) {
  for (const char* line : {"get prv.key", "get prvkey", "set prv.key", "prv.key"}) {
    Board board;
    board.ask(90, line);
    const std::string body = board.body();
    ASSERT_FALSE(body.empty()) << "[" << line << "] was not answered at all";
    const std::string output = outputOf(body);
    EXPECT_EQ(output.rfind("error:", 0), 0u) << "[" << line << "] -> " << output;
    EXPECT_TRUE(board.printer.printed.empty()) << "[" << line << "] ran a row";
    EXPECT_EQ(mm::console::rowOf(line), -1) << line;
  }
  // No row of the table is the key, and no row's line mentions it.
  for (int i = 0; i < mm::console::kRowCount; i++) {
    EXPECT_EQ(std::string(mm::console::kAnswered[i]).find("prv"), std::string::npos)
        << mm::console::kAnswered[i];
  }
}

// ---- one ask at a time, and the same id once ----------------------------------------------------

TEST(OneAtATime, TheSameIdInThreeRepliesRunsOnce) {
  Board board;
  board.ask(31, "status");
  ASSERT_EQ(board.printer.printed.size(), 1u);
  const std::string first = board.body();
  ASSERT_FALSE(first.empty());

  // The ask comes again, twice, as it does in every reply until the server has the result.
  board.ask(31, "status");
  board.ask(31, "status");
  EXPECT_EQ(board.printer.printed.size(), 1u) << "the same ask was run again";
  EXPECT_EQ(board.body(), first) << "and the kept result is what goes";

  // The server takes it, and the same id is still never run again.
  board.asked.onConsoleResultPosted(31, true, false, false);
  EXPECT_EQ(board.body(), "");
  board.ask(31, "status");
  EXPECT_EQ(board.printer.printed.size(), 1u);
  EXPECT_FALSE(board.asked.inHand());
}

TEST(OneAtATime, AResultTheServerDidNotAnswerIsPostedAgainAndNotRunAgain) {
  Board board;
  board.ask(31, "status");
  const std::string first = board.body();
  ASSERT_FALSE(first.empty());

  // A 503: not taken, not found and not refused, so it waits for the next heartbeat's turn.
  board.asked.onConsoleResultPosted(31, false, false, false);
  EXPECT_EQ(board.body(), first);
  EXPECT_EQ(board.printer.printed.size(), 1u);
  EXPECT_TRUE(board.asked.inHand());

  // And then it is taken, and nothing waits.
  board.asked.onConsoleResultPosted(31, true, false, false);
  EXPECT_EQ(board.body(), "");
  EXPECT_FALSE(board.asked.inHand());
}

TEST(OneAtATime, TheFourOhFourAndTheFourHundredBothStopThePosting) {
  for (int which = 0; which < 2; which++) {
    Board board;
    board.ask(31, "status");
    ASSERT_FALSE(board.body().empty());
    board.asked.onConsoleResultPosted(31, false, which == 0, which == 1);
    EXPECT_EQ(board.body(), "") << (which == 0 ? "404" : "400");
    EXPECT_FALSE(board.asked.inHand());
  }
}

TEST(OneAtATime, ASecondAskWhileOneIsInHandIsLeftToTheServer) {
  Board board;
  board.ask(31, "status");
  ASSERT_EQ(board.waitingId(), 31);
  board.ask(32, "jobs");
  EXPECT_EQ(board.printer.printed.size(), 1u) << "a second ask was run while one was in hand";
  EXPECT_EQ(board.waitingId(), 31) << "and the first one's result is still the one that goes";
}

// ---- an ask waits for a job ---------------------------------------------------------------------

TEST(AnAsk, WaitsForAJobToEnd) {
  Board board;
  board.printer.job = true;
  board.ask(31, "status");
  EXPECT_TRUE(board.printer.printed.empty()) << "a report was read while a job was on the air";
  EXPECT_EQ(board.body(), "");

  board.printer.job = false;
  board.asked.step();
  EXPECT_EQ(board.printer.printed.size(), 1u);
  EXPECT_FALSE(board.body().empty());
}

// ---- reboot ---------------------------------------------------------------------------------------

TEST(Reboot, IsAnsweredFirstAndDoneWhenThePostWasTaken) {
  Board board;
  board.ask(31, "reboot");
  EXPECT_EQ(outputOf(board.body()), "restarting\r\n");
  EXPECT_EQ(board.printer.reboots, 0) << "the board restarted before the server had the answer";

  // Still nothing while the post has not been answered.
  board.asked.onConsoleResultPosted(31, false, false, false);
  board.asked.step();
  EXPECT_EQ(board.printer.reboots, 0);

  board.asked.onConsoleResultPosted(31, true, false, false);
  EXPECT_EQ(board.printer.reboots, 0) << "the restart is the loop's, not the call's answer";
  board.asked.step();
  EXPECT_EQ(board.printer.reboots, 1);
  // And once: a second pass does not restart it again.
  board.asked.step();
  EXPECT_EQ(board.printer.reboots, 1);
}

TEST(Reboot, IsNotDoneOnAFourOhFourOrAFourHundred) {
  for (int which = 0; which < 2; which++) {
    Board board;
    board.ask(31, "reboot");
    board.asked.onConsoleResultPosted(31, false, which == 0, which == 1);
    board.asked.step();
    EXPECT_EQ(board.printer.reboots, 0) << (which == 0 ? "404" : "400");
  }
}

TEST(Reboot, IsRefusedInALineWhileSomethingStandsInTheWay) {
  Board board;
  board.printer.noReboot = "an update meshmaster.dk asked for is in hand";
  board.ask(31, "reboot");
  const std::string output = outputOf(board.body());
  EXPECT_EQ(output, "error: an update meshmaster.dk asked for is in hand\r\n");

  // And a refusal earns no restart, whatever the server answers.
  board.asked.onConsoleResultPosted(31, true, false, false);
  board.asked.step();
  EXPECT_EQ(board.printer.reboots, 0);
}

// A row that is not `reboot` never restarts the board, however the post is answered.
TEST(Reboot, NoOtherRowEverRestartsTheBoard) {
  for (int i = 0; i < mm::console::kRowCount; i++) {
    if (i == static_cast<int>(mm::console::Row::Reboot)) continue;
    Board board;
    board.ask(31, mm::console::kAnswered[i]);
    board.asked.onConsoleResultPosted(31, true, false, false);
    board.asked.step();
    EXPECT_EQ(board.printer.reboots, 0) << mm::console::kAnswered[i];
  }
}

// ---- the output -------------------------------------------------------------------------------------

// Deliverable 3, and the rail of README.md: a secret is `set` or `unset` in a captured `get` as it
// is at the cable, and its value is in no byte of what goes to the server. The report is the real
// one - `mm::describeEverySetting`, the one function the console's own `get` calls - over a store
// where every secret key has a value.
TEST(TheOutput, NoSecretsValueIsInACapturedGet) {
  Board board;
  board.ask(31, "get");
  const std::string body = board.body();
  ASSERT_FALSE(body.empty());
  EXPECT_EQ(body.find(board.printer.secret), std::string::npos) << "a secret's value reached the server";

  const std::string output = outputOf(body);
  for (const char* secret : {"wifi.pass", "meshmaster.token", "mqtt1.password", "mqtt2.password"}) {
    const size_t at = output.find(std::string(secret) + " ");
    ASSERT_NE(at, std::string::npos) << secret << " is not in `get` at all";
    EXPECT_EQ(output.substr(at, std::strlen(secret) + 4), std::string(secret) + " set")
        << secret << " is not reported as `set`";
  }
  // And a key with no value says `unset`, which is the other half of the same line.
  EXPECT_NE(output.find("mqtt1.server unset"), std::string::npos) << output;
}

TEST(TheOutput, IsTheBytesTheReportWroteAndSaysCutOnlyWhenItWasCut) {
  Board board;
  board.ask(31, "server");
  const std::string body = board.body();
  EXPECT_EQ(outputOf(body), "server       answered\r\n");
  EXPECT_FALSE(cutOf(body));
}

TEST(TheOutput, AReportLongerThanTheBoundIsTheFirstOfItAndSaysCut) {
  Board board;
  board.printer.longOutput = 3 * mm::console::kOutputCap;
  board.ask(31, "status");
  const std::string body = board.body();
  const std::string output = outputOf(body);
  EXPECT_TRUE(cutOf(body)) << "a report that did not fit did not say so";
  EXPECT_EQ(output.size(), mm::console::kOutputCap);
  EXPECT_EQ(output.rfind("line 000000", 0), 0u) << "the first of it is what was kept";
}

// `dump` is the exception the contract names: the newest whole lines, because the oldest of a log
// are the ones a 4 kB ring is already dropping.
TEST(TheOutput, DumpIsTheNewestWholeLinesAndSaysCut) {
  Board board;
  board.printer.longOutput = 3 * mm::console::kOutputCap;
  board.ask(31, "dump");
  const std::string body = board.body();
  const std::string output = outputOf(body);
  EXPECT_TRUE(cutOf(body));
  EXPECT_LE(output.size(), mm::console::kOutputCap);

  // It begins at a line start and ends with the very last line the report wrote.
  EXPECT_EQ(output.rfind("line ", 0), 0u) << output.substr(0, 40);
  const std::string last = "line 000191  0123456789012345678901234567890123456789012345\r\n";
  EXPECT_EQ(output.size() >= last.size() ? output.substr(output.size() - last.size()) : output, last);
  EXPECT_EQ(output.find("line 000000"), std::string::npos) << "the oldest lines were kept, not the newest";
}

// A capture that fits exactly is not cut.
TEST(TheOutput, AReportThatJustFitsIsNotCut) {
  Board board;
  board.printer.longOutput = 64;  // one line
  board.ask(31, "mesh");
  EXPECT_FALSE(cutOf(board.body()));
}

// ---- the board's own half (a grep over src/main.cpp) ---------------------------------------------

TEST(TheWiring, ThePrinterCallsTheConsolesOwnReportsAndNothingThatWrites) {
  const std::string main = readFile(fs::path(PROJECT_DIR) / "src/main.cpp");
  ASSERT_FALSE(main.empty());
  const std::string print = functionBody(main, "void print(int row, mm::TextOut& out) override {");
  ASSERT_FALSE(print.empty()) << "src/main.cpp has no ConsolePrinter::print";

  // Every report of the table, by the name the console's own host calls it by.
  for (const char* report : {"printStatus(stream)", "printMesh(stream)", "printServer(stream)", "printJobs(stream)",
                             "printSessions(stream)", "printErrors(stream)", "printReboots(stream)",
                             "printDump(stream)", "printUpdate(stream)", "console.printEverySetting(out)",
                             "printMqttStatus(stream)"}) {
    EXPECT_NE(print.find(report), std::string::npos) << report << " is not what the server is answered with";
  }

  // And nothing that sets, erases, fetches, switches, scans or goes on the air.
  for (const char* writer : {"settings.put", "eraseAll", "addTheSecondSlot", "printUpdateSlot", "printUpdateFetch",
                             "printUpdateApply", "printUpdateBack", "fetcher.start", "updater.apply",
                             "updater.goBack", "printWifi", "wifi.scan", "printDiscoverScopes",
                             "observer.discoverScopes", "board.reboot"}) {
    EXPECT_EQ(print.find(writer), std::string::npos)
        << writer << " is reachable from what MeshMaster may ask for";
  }
}

TEST(TheWiring, TheAskIsRunFromTheMainLoopAndNotFromTheJobPump) {
  const std::string main = readFile(fs::path(PROJECT_DIR) / "src/main.cpp");
  ASSERT_FALSE(main.empty());

  const size_t loopAt = main.find("\nvoid loop() {");
  ASSERT_NE(loopAt, std::string::npos);
  const std::string loop = main.substr(loopAt);
  EXPECT_NE(loop.find("consoleAsked.step();"), std::string::npos) << "loop() never runs an ask";

  const size_t pumpAt = main.find("void pumpDuringAJob() {");
  ASSERT_NE(pumpAt, std::string::npos);
  const size_t pumpEnd = main.find("\n}", pumpAt);
  ASSERT_NE(pumpEnd, std::string::npos);
  EXPECT_EQ(main.substr(pumpAt, pumpEnd - pumpAt).find("consoleAsked."), std::string::npos)
      << "an ask is run from inside a job";

  // And the provider is handed over with no buffer of its own beyond the result's: the capture is
  // the one buffer a call of the uplink works in (task p1.32-93).
  EXPECT_NE(main.find("consoleSeams.capture = mm::AgentClient::callScratch();"), std::string::npos);
  EXPECT_NE(main.find("agent.setConsoleProvider(&consoleAsked);"), std::string::npos);
  EXPECT_EQ(main.find("char consoleOutput["), std::string::npos)
      << "a capture buffer of main.cpp's own is back: the report is captured where no call is in "
         "flight, and that buffer already exists";

  // The restart `reboot` earns is this board's own reason, beside the console's.
  EXPECT_NE(main.find("mm::healthNoteReboot(\"asked for from MeshMaster\");"), std::string::npos);
  EXPECT_NE(main.find("mm::healthNoteReboot(\"asked for on the console\");"), std::string::npos);
}

// One function for both `get`s, so the bytes cannot drift apart (task p1.31-88, deliverable 3).
TEST(TheWiring, TheConsolesOwnGetAndTheServersAreOneFunction) {
  const std::string console = readFile(fs::path(PROJECT_DIR) / "src/console/Console.cpp");
  ASSERT_FALSE(console.empty());
  EXPECT_NE(console.find("printEverySetting(out);"), std::string::npos);
  EXPECT_NE(console.find("describeEverySetting("), std::string::npos);
  // And the loop over the table is gone from the console: there is one of it, in src/settings.
  const std::string keys = readFile(fs::path(PROJECT_DIR) / "src/settings/Keys.cpp");
  ASSERT_FALSE(keys.empty());
  EXPECT_NE(keys.find("void describeEverySetting("), std::string::npos);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
