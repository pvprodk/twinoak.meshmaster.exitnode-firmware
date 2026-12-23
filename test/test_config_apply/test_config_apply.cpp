// The apply, on a host: the plan's commands sent once each, in order, with strictly increasing
// sender timestamps; a rejected second command leaves the third `not-sent`; a silence stops the
// sequence and is never sent again; the region sequence sends its lines without waiting and the
// terminator after a failure; and the result is the .NET agent's bytes for the same replies
// (tests/fixtures/contracts/ConfigApplyResult.json, and what ConfigApplyHandlerTests asserts).
//
// The engine (lib/agent-core/src/ConfigApply.cpp) takes an ApplyExchange, and the one below is
// a fake
// repeater: it records every line it is handed with its timestamp, answers from a script, and
// can eat a reply or refuse to build a packet. The board's own exchange is JobRunner's, which a
// host cannot run; the last tests hold that file's text to the two orders that matter - the
// restore after the password line, and no restore around a reboot.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <agent/CliReplies.h>
#include <agent/ConfigApply.h>
#include <agent/ConfigRead.h>
#include <agent/JobEnvelopes.h>

#ifndef FIXTURES_DIR
#error "FIXTURES_DIR must be defined; platformio.ini's [env:native] does it"
#endif
#ifndef PROJECT_DIR
#error "PROJECT_DIR must be defined; platformio.ini's [env:native] does it"
#endif

namespace {

namespace fs = std::filesystem;

std::string readFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  EXPECT_TRUE(in.good()) << "cannot read " << path;
  std::ostringstream all;
  all << in.rdbuf();
  return all.str();
}

std::string fixture(const std::string& name) {
  std::string text = readFile(fs::path(FIXTURES_DIR) / (name + ".json"));
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
  return text;
}

// A repeater on a script: the reply to a line, or one of three silences. `eatFirst` is how many
// of the first sends of that line go unanswered before the rest - the line that ends a region load
// is sent until it is answered, so what it does on try 2 and try 3 is the whole of task p1.33-96.
struct Scripted {
  enum class Kind { Answer, Eat, RefuseToBuild, LeaseOut } kind = Kind::Answer;
  std::string reply;
  int eatFirst = 0;
};

struct SentLine {
  std::string what;
  std::string line;
  uint32_t timestamp = 0;
  bool awaited = false;
  bool retry = false;
  bool escape = false;
};

class FakeRepeater : public mm::ApplyExchange {
 public:
  // The clock in whole seconds, as the RTC's; `unique` is MeshCore's getCurrentTimeUnique
  // (src/MeshCore.h:119-125 at a2921870): the time, or one above the last one handed out.
  uint32_t now = 1'700'000'000;
  uint32_t lastUnique = 0;
  bool regionsAnswer = true;
  std::string regionsValue = "* F\n dk F\ndefault dk";

  std::vector<SentLine> sent;
  std::vector<std::string> logged;
  std::map<std::string, Scripted> script;

  void answer(const std::string& line, const std::string& reply) { script[line] = {Scripted::Kind::Answer, reply, 0}; }
  // Silent for the first `silences` sends of that line, and then this reply.
  void answerAfter(const std::string& line, int silences, const std::string& reply) {
    script[line] = {Scripted::Kind::Answer, reply, silences};
  }
  void eat(const std::string& line) { script[line] = {Scripted::Kind::Eat, ""}; }
  void refuseToBuild(const std::string& line) { script[line] = {Scripted::Kind::RefuseToBuild, ""}; }
  void leaseOutAt(const std::string& line) { script[line] = {Scripted::Kind::LeaseOut, ""}; }

  Sent send(const mm::ApplySend& s, char* reply, size_t cap) override {
    sent.push_back({s.what, s.line, s.timestamp, s.awaitReply, s.retry, s.escape});
    reply[0] = '\0';
    const auto it = script.find(s.line);
    if (it != script.end() && it->second.eatFirst > 0) {
      it->second.eatFirst--;
      return s.awaitReply ? Sent::NoReply : Sent::Answered;
    }
    if (it == script.end()) {
      // A `get` of a key nobody scripted answers `> ?`; anything else is `OK`.
      if (!s.awaitReply) return Sent::Answered;
      std::snprintf(reply, cap, "%s", std::strncmp(s.line, "get ", 4) == 0 ? "> ?" : "OK");
      return Sent::Answered;
    }
    switch (it->second.kind) {
      case Scripted::Kind::Answer:
        if (s.awaitReply) std::snprintf(reply, cap, "%s", it->second.reply.c_str());
        return Sent::Answered;
      case Scripted::Kind::Eat: return s.awaitReply ? Sent::NoReply : Sent::Answered;
      case Scripted::Kind::RefuseToBuild: return Sent::NotSent;
      case Scripted::Kind::LeaseOut:
      default: return Sent::LeaseOut;
    }
  }

  uint32_t nextTimestamp() override {
    if (now <= lastUnique) return ++lastUnique;
    return lastUnique = now;
  }

  bool readRegions(mm::ConfigSnapshot& snapshot) override {
    sent.push_back({"region", "region", nextTimestamp(), true, true, false});
    sent.push_back({"region default", "region default", nextTimestamp(), true, true, false});
    if (!regionsAnswer) return false;
    snapshot.put(mm::kRegionsKey, regionsValue.c_str());
    return true;
  }

  void log(const char* line) override { logged.emplace_back(line); }

  int timesSent(const std::string& line) const {
    int n = 0;
    for (const auto& s : sent) {
      if (s.line == line) n++;
    }
    return n;
  }
  std::vector<std::string> lines() const {
    std::vector<std::string> out;
    for (const auto& s : sent) out.push_back(s.line);
    return out;
  }
};

// The three-command plan of ConfigApplyHandlerTests: advert.interval, flood.max, repeat.
mm::ConfigApplyPlan threeCommands() {
  mm::ConfigApplyPlan plan;
  plan.clear();
  EXPECT_TRUE(plan.addCommand("advert.interval", "set advert.interval 120"));
  EXPECT_TRUE(plan.addCommand("flood.max", "set flood.max 100"));
  EXPECT_TRUE(plan.addCommand("repeat", "set repeat off"));
  std::snprintf(plan.planHash, sizeof plan.planHash, "3f2a9c0d");
  return plan;
}

// A plan with one plain key and the regions entry as RegionCommands.Of spells it (task p4-57):
// the load, two region lines, the blank line, the home, the default and the save.
mm::ConfigApplyPlan withRegions() {
  mm::ConfigApplyPlan plan;
  plan.clear();
  EXPECT_TRUE(plan.addCommand("advert.interval", "set advert.interval 120"));
  EXPECT_TRUE(plan.addCommand("regions", "region load"));
  EXPECT_TRUE(plan.addLine("region load", nullptr, false));
  EXPECT_TRUE(plan.addLine(" eu F", nullptr, false));
  EXPECT_TRUE(plan.addLine("  dk F", nullptr, false));
  EXPECT_TRUE(plan.addLine(mm::kRegionLoadTerminator, "OK - loaded", true));
  EXPECT_TRUE(plan.addLine("region home dk", "home is now", false));
  EXPECT_TRUE(plan.addLine("region default dk", "default scope is now", false));
  EXPECT_TRUE(plan.addLine("region save", "OK", false));
  EXPECT_TRUE(plan.addCommand("repeat", "set repeat off"));
  return plan;
}

std::string resultJson(const mm::ConfigApplyPlan& plan, const mm::ConfigApplyOutcome& out, const mm::ConfigSnapshot& reRead) {
  char buf[4096];
  const size_t len = mm::writeConfigApplyResult(plan, out, reRead, buf, sizeof buf);
  EXPECT_GT(len, 0u);
  return std::string(buf, len);
}

// ------------------------------------------------------------------ the sequence

// Three commands where the second is rejected: the first two on the wire once each, in order,
// the third never; the two sent keys and `ver` read back (ConfigApplyHandlerTests.
// The_second_rejected_stops_the_sequence_the_third_is_not_sent_and_the_two_sent_are_read_back).
TEST(ConfigApply, ARejectedSecondCommandLeavesTheThirdNotSentAndReadsBackWhatWasSent) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.answer("set flood.max 100", "Error, max 64");
  r.answer("get advert.interval", "> 120");
  r.answer("get flood.max", "> 64");
  r.answer("ver", "v1.17.1 (Build: 14 Aug 2026)");
  const mm::ConfigApplyPlan plan = threeCommands();
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;

  const mm::ApplyRun run = mm::runConfigApply(plan, r, out, reRead);

  EXPECT_EQ(run, mm::ApplyRun::Failed);
  EXPECT_EQ(r.lines(), (std::vector<std::string>{"set advert.interval 120", "set flood.max 100", "get advert.interval",
                                                  "get flood.max", "ver"}));
  EXPECT_EQ(r.timesSent("set repeat off"), 0) << "the third line is never on the wire";
  ASSERT_EQ(out.commandCount, 3);
  EXPECT_EQ(out.commands[0].outcome, mm::CommandOutcome::Ok);
  EXPECT_STREQ(out.commands[0].reply, "OK");
  EXPECT_EQ(out.commands[1].outcome, mm::CommandOutcome::Error);
  EXPECT_STREQ(out.commands[1].reply, "Error, max 64");
  EXPECT_EQ(out.commands[2].outcome, mm::CommandOutcome::NotSent);
  EXPECT_FALSE(out.commands[2].hasReply);
  EXPECT_EQ(out.sent(), 2);
  EXPECT_EQ(out.ok(), 1);
  EXPECT_FALSE(out.allOk());
  ASSERT_EQ(reRead.count, 2);
  EXPECT_STREQ(reRead.values[0].key, "advert.interval");
  EXPECT_STREQ(reRead.values[0].value, "120");
  EXPECT_STREQ(reRead.values[1].key, "flood.max");
  EXPECT_STREQ(reRead.values[1].value, "64");
  EXPECT_STREQ(reRead.firmware, "v1.17.1 (Build: 14 Aug 2026)");
  EXPECT_FALSE(out.reReadStopped);

  // The sets are sent once, never retried; the gets take the bounded retry every read takes.
  EXPECT_FALSE(r.sent[0].retry);
  EXPECT_FALSE(r.sent[1].retry);
  EXPECT_TRUE(r.sent[2].retry);
  EXPECT_TRUE(r.sent[4].retry);
}

// Every command of an apply and of its re-read has its own sender timestamp, strictly above the
// one before, even when the clock has not moved a second between them (the region loader's
// lines expect no reply and go out as fast as the budget allows): an equal timestamp is a retry
// the repeater does not run (MyMesh::onPeerDataRecv:709-711).
TEST(ConfigApply, TheSenderTimestampsAreStrictlyIncreasingAcrossTheApplyAndItsReRead) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.answer("set flood.max 100", "OK");
  r.answer("set repeat off", "OK - repeat is now OFF");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  const mm::ApplyRun run = mm::runConfigApply(threeCommands(), r, out, reRead);
  EXPECT_EQ(run, mm::ApplyRun::Ok);
  ASSERT_EQ(r.sent.size(), 7u) << "three sets, three gets, ver";
  for (size_t i = 1; i < r.sent.size(); i++) {
    EXPECT_GT(r.sent[i].timestamp, r.sent[i - 1].timestamp) << "line " << i << ": " << r.sent[i].line;
  }
  EXPECT_EQ(r.sent[0].timestamp, r.now) << "the first is the clock's second";
  EXPECT_EQ(r.sent[6].timestamp, r.now + 6) << "and the clock never moved: each one is one above the last";
  EXPECT_TRUE(out.allOk());
  EXPECT_EQ(out.ok(), 3);
}

// A dropped reply is `no-reply`, stops the sequence, and is never sent again
// (ConfigApplyHandlerTests.A_dropped_reply_is_no_reply_stops_the_sequence_and_is_never_sent_again).
TEST(ConfigApply, ASilenceIsNoReplyStopsTheSequenceAndIsNeverSentAgain) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.eat("set flood.max 100");
  r.answer("get advert.interval", "> 120");
  r.answer("get flood.max", "> 64");
  r.answer("ver", "v1.17.1");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  const mm::ApplyRun run = mm::runConfigApply(threeCommands(), r, out, reRead);
  EXPECT_EQ(run, mm::ApplyRun::Failed);
  EXPECT_EQ(r.timesSent("set flood.max 100"), 1) << "sent once, whatever came back";
  EXPECT_EQ(r.timesSent("set repeat off"), 0);
  EXPECT_EQ(out.commands[1].outcome, mm::CommandOutcome::NoReply);
  EXPECT_FALSE(out.commands[1].hasReply);
  EXPECT_EQ(out.commands[2].outcome, mm::CommandOutcome::NotSent);
  // The key whose reply was lost is read back too: the value may have applied (§5a).
  ASSERT_EQ(reRead.count, 2);
  EXPECT_STREQ(reRead.values[1].key, "flood.max");
  EXPECT_EQ(out.sent(), 2);
  EXPECT_EQ(out.ok(), 1);
}

// The region sequence: the lines that expect no reply are sent without waiting, the answered
// ones are one outcome with every reply joined, and the next command follows.
TEST(ConfigApply, TheRegionSequenceIsOneEntryWithEveryReplyItGotAndItsSilentLinesAreNotWaitedFor) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.answer(" ", "OK - loaded 2 regions");
  r.answer("region home dk", " home is now dk");
  r.answer("region default dk", " default scope is now dk");
  r.answer("region save", "OK");
  r.answer("set repeat off", "OK - repeat is now OFF");
  r.answer("get advert.interval", "> 120");
  r.answer("get repeat", "> off");
  r.answer("ver", "v1.17.1");
  const mm::ConfigApplyPlan plan = withRegions();
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  const mm::ApplyRun run = mm::runConfigApply(plan, r, out, reRead);
  EXPECT_EQ(run, mm::ApplyRun::Ok);
  EXPECT_EQ(r.lines(), (std::vector<std::string>{"set advert.interval 120", "region load", " eu F", "  dk F", " ",
                                                  "region home dk", "region default dk", "region save", "set repeat off",
                                                  "get advert.interval", "region", "region default", "get repeat", "ver"}));
  EXPECT_FALSE(r.sent[1].awaited) << "region load answers nothing";
  EXPECT_FALSE(r.sent[2].awaited) << "a region line answers nothing";
  EXPECT_FALSE(r.sent[3].awaited);
  EXPECT_TRUE(r.sent[4].awaited) << "the blank line answers the count";
  EXPECT_TRUE(r.sent[4].escape);
  ASSERT_EQ(out.commandCount, 3);
  EXPECT_EQ(out.commands[1].outcome, mm::CommandOutcome::Ok);
  EXPECT_STREQ(out.commands[1].reply, "OK - loaded 2 regions | home is now dk | default scope is now dk | OK");
  EXPECT_EQ(out.commands[2].outcome, mm::CommandOutcome::Ok);
  ASSERT_EQ(reRead.count, 3);
  EXPECT_STREQ(reRead.values[1].key, "regions");
  EXPECT_STREQ(reRead.values[1].value, "* F\n dk F\ndefault dk");
  EXPECT_EQ(out.ok(), 3);
  EXPECT_TRUE(out.allOk());
  for (size_t i = 1; i < r.sent.size(); i++) {
    EXPECT_GT(r.sent[i].timestamp, r.sent[i - 1].timestamp) << "line " << i << ": " << r.sent[i].line;
  }
  // **And it says nothing at all about a region load** (task p1.33-96): the blank line was
  // answered `OK - loaded` at the first try, which is the sequence working, and nothing about the
  // sequence working is news to the server.
  EXPECT_FALSE(out.regionLoad.has);
  EXPECT_EQ(r.timesSent(" "), 1);
}

// A region sequence that dies part-way still sends the blank line that ends the load - until it
// arrives every CLI command that repeater hears is read as a region - and nothing else of it;
// the commands after it are not sent.
TEST(ConfigApply, TheRegionSequenceSendsTheTerminatorAfterAFailureAndNothingElseOfIt) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.refuseToBuild("  dk F");
  r.answer(" ", "OK - loaded 1 regions");
  r.answer("get advert.interval", "> 120");
  r.answer("ver", "v1.17.1");
  const mm::ConfigApplyPlan plan = withRegions();
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  const mm::ApplyRun run = mm::runConfigApply(plan, r, out, reRead);
  EXPECT_EQ(run, mm::ApplyRun::Failed);
  // An entry that never left whole is `not-sent`, as the .NET handler records it, and a
  // not-sent key is not read back: only the plain key and `ver`.
  EXPECT_EQ(r.lines(), (std::vector<std::string>{"set advert.interval 120", "region load", " eu F", "  dk F", " ",
                                                  "get advert.interval", "ver"}));
  EXPECT_EQ(r.timesSent(" "), 1) << "the terminator, exactly once";
  EXPECT_TRUE(r.sent[4].escape);
  EXPECT_EQ(r.timesSent("region home dk"), 0);
  EXPECT_EQ(r.timesSent("region save"), 0);
  EXPECT_EQ(r.timesSent("set repeat off"), 0);
  EXPECT_EQ(out.commands[1].outcome, mm::CommandOutcome::NotSent);
  EXPECT_TRUE(out.commands[1].hasReply) << "the reason the line did not go is the record";
  EXPECT_NE(std::string(out.commands[1].reply).find("could not be built"), std::string::npos);
  EXPECT_EQ(out.commands[2].outcome, mm::CommandOutcome::NotSent);
  // The re-read: a not-sent entry was never touched, so only the plain key and ver.
  EXPECT_EQ(r.timesSent("region"), 0) << "regions was not sent, so it is not read back";
  EXPECT_EQ(out.sent(), 1);
  // **Here the member is news** (task p1.33-96), and there is no first-try exception: the load
  // this closed is one this very job opened, and the server reads `closed` as *read the regions
  // again*. The count is the one the repeater named.
  ASSERT_TRUE(out.regionLoad.has);
  EXPECT_EQ(out.regionLoad.state, mm::RegionLoadState::Closed);
  EXPECT_EQ(out.regionLoad.tries, 1);
  EXPECT_TRUE(out.regionLoad.hasRegions);
  EXPECT_EQ(out.regionLoad.regions, 1);
}

// ---------------------------------------------------- the line that ends a load (task p1.33-96)

// Ebeltoft's fault, the other way round: the closing line is answered at the **third** try, and
// the apply ends exactly as one answered at the first does - the entry's own reply is the count
// line, every later line of the entry runs, and the re-read is made. What differs is the result's
// `regionLoad`, which says the load took three tries to close.
TEST(ConfigApply, AnApplyWhoseClosingLineIsAnsweredAtTheThirdTryEndsAsOneAnsweredAtTheFirst) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.answerAfter(" ", 2, "OK - loaded 2 regions");
  r.answer("region home dk", " home is now dk");
  r.answer("region default dk", " default scope is now dk");
  r.answer("region save", "OK");
  r.answer("set repeat off", "OK - repeat is now OFF");
  r.answer("get advert.interval", "> 120");
  r.answer("get repeat", "> off");
  r.answer("ver", "v1.17.1");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;

  const mm::ApplyRun run = mm::runConfigApply(withRegions(), r, out, reRead);

  EXPECT_EQ(run, mm::ApplyRun::Ok);
  EXPECT_EQ(r.timesSent(" "), 3) << "sent until it was answered";
  EXPECT_TRUE(out.allOk());
  EXPECT_STREQ(out.commands[1].reply, "OK - loaded 2 regions | home is now dk | default scope is now dk | OK");
  EXPECT_EQ(r.timesSent("region save"), 1) << "the entry goes on from where the load ended";
  EXPECT_EQ(r.timesSent("ver"), 1) << "and the re-read is made";
  ASSERT_TRUE(out.regionLoad.has);
  EXPECT_EQ(out.regionLoad.state, mm::RegionLoadState::Closed);
  EXPECT_EQ(out.regionLoad.tries, 3);
  EXPECT_TRUE(out.regionLoad.hasRegions);
  EXPECT_EQ(out.regionLoad.regions, 2);
}

// And the fault itself: no try is answered. The line goes out three times and no fourth, nothing
// after it is sent - the rest of the entry, the commands behind it and the whole re-read - and the
// apply is `unreachable` rather than `failed`, because what is wrong is the console and not the
// plan.
TEST(ConfigApply, AnApplyWhoseClosingLineIsNeverAnsweredSendsItThreeTimesAndSaysUnanswered) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.eat(" ");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;

  const mm::ApplyRun run = mm::runConfigApply(withRegions(), r, out, reRead);

  EXPECT_EQ(run, mm::ApplyRun::Unreachable);
  EXPECT_EQ(r.timesSent(" "), 3) << "three tries and no fourth";
  EXPECT_EQ(r.lines(), (std::vector<std::string>{"set advert.interval 120", "region load", " eu F", "  dk F", " ", " ",
                                                 " "}));
  EXPECT_EQ(r.timesSent("region home dk"), 0) << "nothing more of the entry";
  EXPECT_EQ(r.timesSent("set repeat off"), 0) << "nor the command behind it";
  EXPECT_EQ(r.timesSent("get advert.interval"), 0) << "nor one line of the re-read";
  EXPECT_EQ(r.timesSent("ver"), 0);
  EXPECT_TRUE(out.reReadStopped);
  EXPECT_EQ(out.commands[1].outcome, mm::CommandOutcome::NoReply);
  EXPECT_EQ(out.commands[2].outcome, mm::CommandOutcome::NotSent);
  ASSERT_TRUE(out.regionLoad.has);
  EXPECT_EQ(out.regionLoad.state, mm::RegionLoadState::Unanswered);
  EXPECT_EQ(out.regionLoad.tries, 3);
  EXPECT_FALSE(out.regionLoad.hasRegions) << "there is no count where nothing answered";
}

// Each try is a transaction with a sender timestamp of its own, strictly above the last: a
// timestamp equal to the one before it is a *retry* that `MyMesh::onPeerDataRecv` runs nothing for
// and answers nothing to (MyMesh.cpp:843 and 870-874 at a2921870), so three tries that shared one would be
// one try and two packets thrown away - which is the very silence being read here.
TEST(ConfigApply, NoTwoTriesOfTheClosingLineShareASenderTimestamp) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.answerAfter(" ", 2, "OK - loaded 2 regions");
  r.answer("region home dk", " home is now dk");
  r.answer("region default dk", " default scope is now dk");
  r.answer("region save", "OK");
  r.answer("set repeat off", "OK - repeat is now OFF");
  r.answer("ver", "v1.17.1");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;

  mm::runConfigApply(withRegions(), r, out, reRead);

  std::vector<uint32_t> tries;
  for (const SentLine& line : r.sent) {
    if (line.line == " ") tries.push_back(line.timestamp);
  }
  ASSERT_EQ(tries.size(), 3u);
  EXPECT_GT(tries[1], tries[0]);
  EXPECT_GT(tries[2], tries[1]);
  for (const SentLine& line : r.sent) {
    if (line.line == " ") {
      EXPECT_TRUE(line.escape) << "every try goes out past the lease";
      EXPECT_FALSE(line.retry) << "and none of them is the bounded retry of a read";
    }
  }
  // And the whole series is still strictly increasing with the three of them in it.
  for (size_t i = 1; i < r.sent.size(); i++) {
    EXPECT_GT(r.sent[i].timestamp, r.sent[i - 1].timestamp) << "line " << i << ": " << r.sent[i].line;
  }
}

// What the closing line's answer says, read off the reply the way both ends read it.
TEST(RegionLoad, TheAnswerSaysWhetherALoadWasOpenAndHowManyRegionsItLoaded) {
  bool hasCount = false;
  int count = 0;
  EXPECT_TRUE(mm::regionLoadClosedBy("OK - loaded 7 regions", hasCount, count));
  EXPECT_TRUE(hasCount);
  EXPECT_EQ(count, 7);
  EXPECT_TRUE(mm::regionLoadClosedBy("OK - loaded 0 regions", hasCount, count));
  EXPECT_TRUE(hasCount);
  EXPECT_EQ(count, 0);
  // A firmware that words the rest of the line differently still says how many.
  EXPECT_TRUE(mm::regionLoadClosedBy("OK - loaded 12", hasCount, count));
  EXPECT_EQ(count, 12);
  // And one that names no number at all is still a load that was open.
  EXPECT_TRUE(mm::regionLoadClosedBy("OK - loaded regions", hasCount, count));
  EXPECT_FALSE(hasCount);
  // Everything else is "no load is open now", which is what the line is answered outside the mode.
  EXPECT_FALSE(mm::regionLoadClosedBy("Unknown command", hasCount, count));
  EXPECT_FALSE(mm::regionLoadClosedBy("OK", hasCount, count));
  EXPECT_FALSE(mm::regionLoadClosedBy("", hasCount, count));
  EXPECT_FALSE(mm::regionLoadClosedBy(nullptr, hasCount, count));
  // The three words, as the contract spells them.
  EXPECT_STREQ(mm::regionLoadStateName(mm::RegionLoadState::Closed), "closed");
  EXPECT_STREQ(mm::regionLoadStateName(mm::RegionLoadState::None), "none");
  EXPECT_STREQ(mm::regionLoadStateName(mm::RegionLoadState::Unanswered), "unanswered");
  // And the one space the line is, because `StrHelper::isBlank` takes a run of spaces and
  // `onPeerDataRecv` reads a text as a command only past its five-byte header.
  EXPECT_STREQ(mm::kRegionLoadTerminator, " ");
  EXPECT_EQ(mm::kRegionLoadMaxTries, 3);
}

// **A silence that is no silence to read** (task p1.33-96): the three lines this firmware sends
// that the repeater answers with nothing by design. Since task p1.36-102 the library asks this of
// nothing - no closing line follows a silence any more - and the reading stays because it is the
// .NET agent's own table and because a consumer composing its own lines needs it.
TEST(RegionLoad, ThreeLinesAreAnsweredWithNothingByDesign) {
  const std::string own = std::string(64, 'a');
  EXPECT_TRUE(mm::cliSilenceIsTheAnswer("reboot", own.c_str()));
  EXPECT_TRUE(mm::cliSilenceIsTheAnswer("region load", own.c_str()));
  EXPECT_TRUE(mm::cliSilenceIsTheAnswer(("setperm " + own + " 1").c_str(), own.c_str()));
  EXPECT_TRUE(mm::cliSilenceIsTheAnswer(("setperm " + std::string(64, 'A') + " 0").c_str(), own.c_str()))
      << "the key is hex and the comparison is case-folded, as sameKey is";
  // Somebody else's entry leaves this session at admin, so its silence is a silence like any
  // other - and so is every line of the rest of the console.
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer(("setperm " + std::string(64, 'b') + " 1").c_str(), own.c_str()));
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer("set tx 20", own.c_str()));
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer("region save", own.c_str()));
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer("region default dk", own.c_str()));
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer("get name", own.c_str()));
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer("ver", own.c_str()));
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer(nullptr, own.c_str()));
  // A board that does not know its own key cannot judge the one clause that needs it, and reads
  // such a line as any other.
  EXPECT_FALSE(mm::cliSilenceIsTheAnswer(("setperm " + own + " 1").c_str(), nullptr));
}

// **The table of lines that may be sent again** (task p1.36-102; meshmaster.dk's task p4.66-301,
// whose two columns these are). The rule is *running it twice leaves the repeater as running it
// once does, or costs one more advert*, and every row of it is a branch of `CommonCLI` at the pin.
TEST(RegionLoad, TheTableOfConsoleLinesThatMayBeRepeated) {
  const std::string own = std::string(64, 'a');
  const char* const ours = own.c_str();

  // The contract's left column, line for line.
  EXPECT_TRUE(mm::cliLineMayBeRepeated("get name", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("get radio", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("set tx 20", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("set name Grenaa Chimney #1", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("ver", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("clock", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("neighbors", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("region", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("region get dk", ours)) << "the forms of region that only read";
  EXPECT_TRUE(mm::cliLineMayBeRepeated("region home", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("region default", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("advert", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("advert.zerohop", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated("time 1790000000", ours));
  EXPECT_TRUE(mm::cliLineMayBeRepeated(("setperm " + own + " 0").c_str(), ours))
      << "once it has run this key is no longer admin, so the second send runs nothing";
  EXPECT_TRUE(mm::cliLineMayBeRepeated(("setperm " + std::string(64, 'A') + " 0").c_str(), ours))
      << "the key is hex and the comparison is case-folded";
  // `board` is the only line here the contract's table names in neither column: it is a
  // `config.read`'s second extra line and it only reads, which is the rule the table applies.
  EXPECT_TRUE(mm::cliLineMayBeRepeated("board", ours));

  // And the right-hand column: every other line goes once.
  EXPECT_FALSE(mm::cliLineMayBeRepeated("reboot", ours));
  EXPECT_FALSE(mm::cliLineMayBeRepeated("password x", ours));
  EXPECT_FALSE(mm::cliLineMayBeRepeated("set prv.key x", ours)) << "this repeater's identity, and no preference";
  EXPECT_FALSE(mm::cliLineMayBeRepeated(("setperm " + std::string(64, 'b') + " 0").c_str(), ours))
      << "somebody else's entry: a revoke of theirs, which no silence may be spent twice on";
  EXPECT_FALSE(mm::cliLineMayBeRepeated(("setperm " + own + " 1").c_str(), ours))
      << "our own key at any level but 0 is the line that cannot be asked twice (task p1.10-48)";
  EXPECT_FALSE(mm::cliLineMayBeRepeated("region load", ours));
  EXPECT_FALSE(mm::cliLineMayBeRepeated("region save", ours));
  EXPECT_FALSE(mm::cliLineMayBeRepeated("region default dk", ours)) << "that form sets the scope";
  EXPECT_FALSE(mm::cliLineMayBeRepeated("region home dk", ours));
  EXPECT_FALSE(mm::cliLineMayBeRepeated("region put dk", ours));
  EXPECT_FALSE(mm::cliLineMayBeRepeated("clock sync", ours)) << "the bare `clock` reads; this one sets";
  EXPECT_FALSE(mm::cliLineMayBeRepeated(mm::kRegionLoadTerminator, ours)) << "the closing line has tries of its own";
  EXPECT_FALSE(mm::cliLineMayBeRepeated("", ours));
  EXPECT_FALSE(mm::cliLineMayBeRepeated(nullptr, ours));
  // A board that does not know its own key cannot judge the `setperm` clause, and the line goes
  // once - which is where it was.
  EXPECT_FALSE(mm::cliLineMayBeRepeated(("setperm " + own + " 0").c_str(), nullptr));
  // The indent `handleCommand` skips is skipped here too, as `cliSilenceIsTheAnswer` skips it.
  EXPECT_TRUE(mm::cliLineMayBeRepeated("  get name", ours));
  // And three is the bound every one of them shares with a request.
  EXPECT_EQ(mm::kNoLoginMaxTries, 3);
}

// **The part of that table a job that logs in leaves out** (task p1.38-105): the lines that write
// a value. In a job that logs in to nobody they go again, by the table; in a job that logs in
// they go once, as they did before that task, and what goes three times there is the rest - what
// only asks, and the two adverts.
TEST(RegionLoad, TheLinesOfThatTableThatWriteAValue) {
  const std::string own = std::string(64, 'a');
  EXPECT_TRUE(mm::cliLineWritesAValue("set tx 20"));
  EXPECT_TRUE(mm::cliLineWritesAValue("set name Grenaa Chimney #1"));
  EXPECT_TRUE(mm::cliLineWritesAValue("time 1790000000"));
  EXPECT_TRUE(mm::cliLineWritesAValue(("setperm " + own + " 0").c_str()));
  EXPECT_TRUE(mm::cliLineWritesAValue("  set tx 20")) << "the indent `handleCommand` skips is skipped here too";

  for (const char* asks : {"get name", "get radio", "ver", "clock", "neighbors", "board", "region", "region get dk",
                           "region home", "region default", "advert", "advert.zerohop"}) {
    EXPECT_FALSE(mm::cliLineWritesAValue(asks)) << asks;
    EXPECT_TRUE(mm::cliLineMayBeRepeated(asks, own.c_str())) << asks << ": three tries in every job";
  }
  EXPECT_FALSE(mm::cliLineWritesAValue("settle")) << "the word, and not a line that begins with its letters";
  EXPECT_FALSE(mm::cliLineWritesAValue("set")) << "no argument, no value";
  EXPECT_FALSE(mm::cliLineWritesAValue(""));
  EXPECT_FALSE(mm::cliLineWritesAValue(nullptr));
  // One number in every job, under both of its names.
  EXPECT_EQ(mm::kMaxTries, 3);
  EXPECT_EQ(mm::kNoLoginMaxTries, mm::kMaxTries);
}

// The terminator goes out even when the sequence died of the lease: a repeater left in load mode
// is worse than one packet past a lease. And the job is `timeout`, with its data.
TEST(ConfigApply, TheTerminatorGoesOutEvenWhenTheLeaseRanOutUnderTheSequence) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.leaseOutAt("  dk F");
  r.answer(" ", "OK - loaded 1 regions");
  const mm::ConfigApplyPlan plan = withRegions();
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  const mm::ApplyRun run = mm::runConfigApply(plan, r, out, reRead);
  EXPECT_EQ(run, mm::ApplyRun::Timeout);
  EXPECT_EQ(r.timesSent(" "), 1);
  EXPECT_EQ(out.commands[1].outcome, mm::CommandOutcome::NotSent);
  EXPECT_NE(std::string(out.commands[1].reply).find("lease ran out"), std::string::npos);
}

// The re-read stops at the first key the repeater does not answer at all; what was read stands
// and `ver` is not asked for.
TEST(ConfigApply, TheReReadStopsAtTheFirstSilenceAndTheJobIsStillOkWhenEverySetWasAnswered) {
  FakeRepeater r;
  r.answer("set advert.interval 120", "OK");
  r.answer("set flood.max 100", "OK");
  r.answer("set repeat off", "OK - repeat is now OFF");
  r.answer("get advert.interval", "> 120");
  r.eat("get flood.max");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  const mm::ApplyRun run = mm::runConfigApply(threeCommands(), r, out, reRead);
  EXPECT_EQ(run, mm::ApplyRun::Ok) << "the re-read is the server's evidence, not the job's outcome";
  EXPECT_TRUE(out.reReadStopped);
  EXPECT_EQ(r.timesSent("get repeat"), 0);
  EXPECT_EQ(r.timesSent("ver"), 0);
  ASSERT_EQ(reRead.count, 1);
  EXPECT_STREQ(reRead.firmware, "");
}

// A `get` the repeater answers with something other than `> value` is a raw line, command in
// front, as ConfigReadHandler records one.
TEST(ConfigApply, AReReadThatIsNotAValueIsARawLineWithTheCommandInFront) {
  FakeRepeater r;
  r.answer("set flood.max 100", "OK");
  r.answer("get flood.max", "??: flood.max");
  r.answer("ver", "v1.17.1");
  mm::ConfigApplyPlan plan;
  plan.clear();
  plan.addCommand("flood.max", "set flood.max 100");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  mm::runConfigApply(plan, r, out, reRead);
  EXPECT_EQ(reRead.count, 0);
  ASSERT_EQ(reRead.rawCount, 1);
  EXPECT_STREQ(reRead.raw[0], "get flood.max: ??: flood.max");
}

// ------------------------------------------------------------------ the result

// ConfigApplyResult.json, byte for byte: the sample ContractsTests writes, built as the outcome
// the engine would leave for those replies.
TEST(ConfigApplyResult, TheSameOutcomeMakesTheDotNetFixtureByteForByte) {
  mm::ConfigApplyPlan plan;
  plan.clear();
  ASSERT_TRUE(plan.addCommand("repeat", "set repeat on"));
  ASSERT_TRUE(plan.addCommand("flood.max", "set flood.max 100"));
  ASSERT_TRUE(plan.addCommand("name", "set name X"));
  mm::ConfigApplyOutcome out;
  out.clear();
  out.commandCount = 3;
  out.commands[0].outcome = mm::CommandOutcome::Ok;
  out.commands[0].setReply("OK - repeat is now ON");
  out.commands[1].outcome = mm::CommandOutcome::Error;
  out.commands[1].setReply("Error, max 64");
  out.commands[2].outcome = mm::CommandOutcome::NotSent;
  mm::ConfigSnapshot reRead;
  reRead.clear();
  reRead.put("repeat", "on");
  reRead.put("flood.max", "64");
  reRead.addRaw("get flood.max.advert: ??: flood.max.advert");
  std::snprintf(reRead.firmware, sizeof reRead.firmware, "v1.17.1 (Build: 14 Aug 2026)");

  EXPECT_EQ(resultJson(plan, out, reRead), fixture("ConfigApplyResult"));
}

// The same through the engine: the replies of the fixture, and the bytes of the fixture's
// `commands` come out of the run rather than out of a hand-built outcome.
TEST(ConfigApplyResult, TheEngineMakesTheFixturesCommandsForTheFixturesReplies) {
  FakeRepeater r;
  r.answer("set repeat on", "OK - repeat is now ON");
  r.answer("set flood.max 100", "Error, max 64");
  r.answer("get repeat", "> on");
  r.answer("get flood.max", "> 64");
  r.answer("ver", "v1.17.1 (Build: 14 Aug 2026)");
  mm::ConfigApplyPlan plan;
  plan.clear();
  plan.addCommand("repeat", "set repeat on");
  plan.addCommand("flood.max", "set flood.max 100");
  plan.addCommand("name", "set name X");
  mm::ConfigApplyOutcome out;
  mm::ConfigSnapshot reRead;
  mm::runConfigApply(plan, r, out, reRead);
  const std::string json = resultJson(plan, out, reRead);
  const std::string expected = fixture("ConfigApplyResult");
  // Everything but the raw line, which the fixture's sample invents for a key no command sent.
  EXPECT_EQ(json.substr(0, json.find("\"reReadRaw\"")), expected.substr(0, expected.find("\"reReadRaw\"")));
  EXPECT_EQ(json.substr(json.find("\"firmware\"")), expected.substr(expected.find("\"firmware\"")));
  EXPECT_NE(json.find("\"reReadRaw\":[]"), std::string::npos);
}

TEST(ConfigApplyResult, AnEmptyReReadIsAnEmptyObjectAndAFirmwareNotReadIsLeftOut) {
  mm::ConfigApplyPlan plan;
  plan.clear();
  plan.addCommand("name", "set name X");
  mm::ConfigApplyOutcome out;
  out.clear();
  out.commandCount = 1;
  out.commands[0].outcome = mm::CommandOutcome::NoReply;
  mm::ConfigSnapshot reRead;
  reRead.clear();
  EXPECT_EQ(resultJson(plan, out, reRead),
            "{\"commands\":[{\"key\":\"name\",\"command\":\"set name X\",\"outcome\":\"no-reply\",\"isOk\":false,"
            "\"wasSent\":true}],\"reRead\":{},\"reReadRaw\":[],\"sent\":1,\"ok\":0,\"allOk\":false}");
}

// ------------------------------------------------------------------ the plan's bounds

TEST(ConfigApplyPlan, APlanThisFirmwareCannotHoldIsRefusedByNameAndNothingOfItIsSent) {
  mm::ConfigApplyPlan plan;
  plan.clear();
  for (int i = 0; i < mm::kMaxApplyCommands; i++) {
    char key[16];
    std::snprintf(key, sizeof key, "k%d", i);
    EXPECT_TRUE(plan.addCommand(key, "set x 1")) << i;
  }
  EXPECT_FALSE(plan.addCommand("one more", "set x 1"));
  EXPECT_TRUE(plan.refused);
  EXPECT_NE(std::string(plan.refusedWhy).find("more than"), std::string::npos) << plan.refusedWhy;

  mm::ConfigApplyPlan lines;
  lines.clear();
  lines.addCommand("regions", "region load");
  for (int i = 0; i < mm::kMaxApplyLines; i++) EXPECT_TRUE(lines.addLine(" r", nullptr, false)) << i;
  EXPECT_FALSE(lines.addLine(" r", nullptr, false));
  EXPECT_TRUE(lines.refused);

  mm::ConfigApplyPlan broken;
  broken.clear();
  EXPECT_FALSE(broken.addCommand("name", "set name\nreboot"));
  EXPECT_TRUE(broken.refused);
  EXPECT_NE(std::string(broken.refusedWhy).find("line break"), std::string::npos) << broken.refusedWhy;

  mm::ConfigApplyPlan empty;
  empty.clear();
  EXPECT_FALSE(empty.addCommand("", "set name X"));
  EXPECT_TRUE(empty.refused);
  EXPECT_FALSE(empty.addCommand("name", ""));

  mm::ConfigApplyPlan blank;
  blank.clear();
  blank.addCommand("regions", "region load");
  EXPECT_FALSE(blank.addLine("", nullptr, false)) << "an empty line would never reach handleCommand";
  EXPECT_TRUE(blank.refused);
}

TEST(ConfigApplyPlan, TheLinesAndTheirExpectationsAreReadBackAsTheyWerePut) {
  const mm::ConfigApplyPlan plan = withRegions();
  ASSERT_EQ(plan.commandCount, 3);
  EXPECT_EQ(plan.commands[0].lineCount, 0) << "a plain set is its one command";
  EXPECT_EQ(plan.commands[1].lineCount, 7);
  EXPECT_EQ(plan.commands[1].firstLine, 0);
  EXPECT_STREQ(plan.lineText(0), "region load");
  EXPECT_EQ(plan.lineExpect(0), nullptr);
  EXPECT_STREQ(plan.lineText(3), " ");
  EXPECT_STREQ(plan.lineExpect(3), "OK - loaded");
  EXPECT_TRUE(plan.lines[3].escape);
  EXPECT_STREQ(plan.lineText(6), "region save");
  EXPECT_STREQ(plan.lineExpect(6), "OK");
  EXPECT_FALSE(plan.lines[6].escape);
}

// ------------------------------------------------------------------ CliReplies

// Every spelling CommonCLI at a2921870 refuses with, and the answers that are not refusals.
TEST(CliReplies, TheHardErrorsAreCommonClisSpellingsAndAnAnswerIsNotOne) {
  EXPECT_TRUE(mm::cliReplyIsHardError("Error, max 64"));
  EXPECT_TRUE(mm::cliReplyIsHardError("ERROR: dutycycle must be 1-100"));
  EXPECT_TRUE(mm::cliReplyIsHardError("Error: interval range is 60-240 minutes"));
  EXPECT_TRUE(mm::cliReplyIsHardError("ERR: clock cannot go backwards"));
  EXPECT_TRUE(mm::cliReplyIsHardError("(ERR: clock cannot go backwards)"));
  EXPECT_TRUE(mm::cliReplyIsHardError("unknown config: foo"));
  EXPECT_TRUE(mm::cliReplyIsHardError("??: foo"));
  EXPECT_TRUE(mm::cliReplyIsHardError("Unknown command"));
  EXPECT_TRUE(mm::cliReplyIsHardError("Err - bad params"));
  EXPECT_TRUE(mm::cliReplyIsHardError("  Error, bad chars")) << "leading whitespace is skipped";
  EXPECT_FALSE(mm::cliReplyIsHardError("OK"));
  EXPECT_FALSE(mm::cliReplyIsHardError("OK - Advert sent"));
  EXPECT_FALSE(mm::cliReplyIsHardError("> TwinOak Risskov"));
  EXPECT_FALSE(mm::cliReplyIsHardError("14:05 - 23/9/2026 UTC"));
  EXPECT_FALSE(mm::cliReplyIsHardError("v1.17.1 (Build: 14 Aug 2026)"));
  EXPECT_FALSE(mm::cliReplyIsHardError("a1 42 7.25"));
  EXPECT_FALSE(mm::cliReplyIsHardError("password now: x"));
  EXPECT_FALSE(mm::cliReplyIsHardError(nullptr)) << "silence is not a reply and not an error either";
  EXPECT_FALSE(mm::cliReplyIsHardError(""));
}

TEST(CliReplies, AConfirmationStartsWithWhatTheLineExpectsOrdinal) {
  EXPECT_TRUE(mm::cliReplyIsConfirmed("OK"));
  EXPECT_TRUE(mm::cliReplyIsConfirmed("OK - repeat is now OFF"));
  EXPECT_TRUE(mm::cliReplyIsConfirmed("  OK - 50.0%"));
  EXPECT_FALSE(mm::cliReplyIsConfirmed("ok")) << "ordinal: the firmware writes OK";
  EXPECT_FALSE(mm::cliReplyIsConfirmed("(OK - stats reset)"));
  EXPECT_FALSE(mm::cliReplyIsConfirmed("Error, max 64"));
  EXPECT_FALSE(mm::cliReplyIsConfirmed(nullptr));
  EXPECT_TRUE(mm::cliReplyIsConfirmed(" home is now dk", "home is now"));
  EXPECT_TRUE(mm::cliReplyIsConfirmed(" default scope is now dk", "default scope is now"));
  EXPECT_TRUE(mm::cliReplyIsConfirmed("OK - loaded 5 regions", "OK - loaded"));
  EXPECT_FALSE(mm::cliReplyIsConfirmed("Err - unknown region", "home is now"));
}

// ------------------------------------------------------------------ the writes on the board

// A host cannot run JobRunner, so the two orders that matter are held on its text (as
// test_credentials holds the wipe): the password line is sent, then the restore, then the
// session is dropped; and a reboot marks the restore done before its command and never sends
// one.
TEST(TheWritesOnTheBoard, PasswordSetRestoresAfterThePasswordLineAndThenDropsTheSession) {
  const std::string runner = readFile(fs::path(PROJECT_DIR) / "lib/agent-core/src/JobRunner.cpp");
  const size_t handler = runner.find("Outcome JobRunner::runPasswordSet(");
  const size_t next = runner.find("Outcome JobRunner::runReboot(", handler);
  ASSERT_NE(handler, std::string::npos);
  ASSERT_NE(next, std::string::npos);
  const std::string body = runner.substr(handler, next - handler);

  const size_t line = body.find("cliLine(job, ctx, what, g_secretLine, false, 0, true)");
  const size_t wiped = body.find("wipeBytes(g_secretLine, sizeof g_secretLine);");
  const size_t restore = body.find("restoreAcl(job, ctx, sent);");
  const size_t dropped = body.find("sessions_.invalidate(job.repeaterKey);");
  ASSERT_NE(line, std::string::npos) << "the password line, sent once and marked sensitive";
  ASSERT_NE(wiped, std::string::npos);
  ASSERT_NE(restore, std::string::npos);
  ASSERT_NE(dropped, std::string::npos);
  EXPECT_LT(line, wiped) << "the secret line is wiped right after the send";
  EXPECT_LT(wiped, restore) << "the restore comes after the password line";
  EXPECT_LT(restore, dropped) << "and only then is the session dropped";
  EXPECT_EQ(body.find("restoreAcl(", 0), restore) << "one restore, after the line";
  // The echo is compared and never recorded: the reply buffer is wiped before the restore's
  // reply could overwrite it, and the result carries the redacted sentence.
  const size_t replyWiped = body.find("wipeBytes(g_cliReply, sizeof g_cliReply);");
  ASSERT_NE(replyWiped, std::string::npos);
  EXPECT_LT(replyWiped, restore);
  EXPECT_NE(body.find("kPasswordSetAdminReplyRedacted"), std::string::npos);
  // No log line takes the new password or the secret line as an argument: every g_log.add of
  // the handler is read for the two names.
  size_t at = 0;
  int logLines = 0;
  while ((at = body.find("g_log.add(", at)) != std::string::npos) {
    const size_t end = body.find(");", at);
    const std::string call = body.substr(at, end - at);
    EXPECT_EQ(call.find("newPassword"), std::string::npos) << call;
    EXPECT_EQ(call.find("g_secretLine"), std::string::npos) << call;
    logLines++;
    at = end;
  }
  EXPECT_GT(logLines, 5);
}

TEST(TheWritesOnTheBoard, RebootSendsNoRestoreAndDropsTheSession) {
  const std::string runner = readFile(fs::path(PROJECT_DIR) / "lib/agent-core/src/JobRunner.cpp");
  const size_t handler = runner.find("Outcome JobRunner::runReboot(");
  const size_t next = runner.find("// ------------------------------------------------------------------ the runner", handler);
  ASSERT_NE(handler, std::string::npos);
  ASSERT_NE(next, std::string::npos);
  const std::string body = runner.substr(handler, next - handler);

  const size_t skipped = body.find("ctx.aclRestoreDone = true;");
  const size_t command = body.find("cliLine(job, ctx, \"cli 'reboot'\", \"reboot\", false)");
  const size_t dropped = body.find("sessions_.invalidate(job.repeaterKey);");
  ASSERT_NE(skipped, std::string::npos) << "the restore is marked done, with the reason logged";
  ASSERT_NE(command, std::string::npos);
  ASSERT_NE(dropped, std::string::npos);
  EXPECT_LT(skipped, command) << "before the command, so the runner sends none after it either";
  EXPECT_LT(command, dropped);
  EXPECT_EQ(body.find("restoreAcl("), std::string::npos) << "no restore is ever sent around a reboot";
}

// Every write goes through the single send: `cliLine(..., false)` or the engine's `retry`
// false, never the bounded retry a read gets.
TEST(TheWritesOnTheBoard, EveryWriteIsSentOnce) {
  const std::string runner = readFile(fs::path(PROJECT_DIR) / "lib/agent-core/src/JobRunner.cpp");
  const size_t from = runner.find("class JobRunner::ApplyOnTheAir");
  const size_t to = runner.find("// ------------------------------------------------------------------ the runner", from);
  ASSERT_NE(from, std::string::npos);
  ASSERT_NE(to, std::string::npos);
  const std::string writes = runner.substr(from, to - from);
  // The engine's lines are sent with the retry the engine asked for (its sets never retry, its
  // gets do); every other cliLine in the writes is `false`.
  size_t at = 0;
  int calls = 0;
  while ((at = writes.find("cliLine(job", at)) != std::string::npos) {
    const size_t end = writes.find(");", at);
    const std::string call = writes.substr(at, end - at);
    if (call.find("s.retry") == std::string::npos) {
      EXPECT_NE(call.find(", false"), std::string::npos) << call;
    }
    calls++;
    at = end;
  }
  EXPECT_EQ(calls, 6) << "the engine's line, cli, advert, clock, password, reboot";
  EXPECT_EQ(writes.find("request(job"), std::string::npos) << "no write is a REQ";
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
