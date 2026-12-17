// The log followed from MeshMaster (task p1.31-89; meshmaster.dk's task p4.63-293).
//
// Three things are held here. **The ring numbers its lines** and hands over the whole lines from a
// given number on (agent/LogRing.h), which is what a follow is made of. **The follow itself**
// (src/console/Followed.h): where it starts, how the cursor moves, what `lost` counts, what each
// of the server's four answers does, and that it writes no line of its own per post - a board at
// `log.level debug` must not follow its own following. **And where the ring's storage comes from**
// (src/platform/LogStorage.h): four static kilobytes on a board with no PSRAM, as before this
// task, and sixty-four kilobytes of PSRAM on a board that has it - behind the one seam, so that a
// host test can stand in for the PSRAM allocator.
//
// What the bytes of a post are is test/test_envelopes'; what the loop does with them is
// test/test_loop's. This suite is the machine between the ring and the body.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <agent/Credentials.h>
#include <agent/Envelopes.h>
#include <agent/Log.h>
#include <agent/LogRing.h>

#include "console/Followed.h"
#include "observer/Board.h"
#include "platform/LogStorage.h"

#ifndef PROJECT_DIR
#error "PROJECT_DIR must be defined; platformio.ini's [env:native] does it"
#endif

namespace {

namespace fs = std::filesystem;

std::string readFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  EXPECT_TRUE(in.good()) << "cannot read " << p.generic_string();
  std::ostringstream all;
  all << in.rdbuf();
  return all.str();
}

// Where a post is written in this suite: the same buffer the board lends it, which is the one a
// call of the uplink works in (mm::settings::kCallScratchCap, 7 168 bytes).
constexpr size_t kScratchCap = 7168;
char g_scratch[kScratchCap];

uint32_t g_epoch = 1797442812u;  // 2026-12-16T17:40:12Z
uint32_t epochNow() { return g_epoch; }

// One line as the port prints one: the stamp, the level, the text and CR LF.
void addLine(mm::LogRing& ring, const char* text) {
  char line[512];
  const int n = std::snprintf(line, sizeof line, "[17:40:%02u] I %s\r\n", 0u, text);
  ring.add(line, static_cast<size_t>(n));
}

void addLines(mm::LogRing& ring, int count, const char* what = "line") {
  for (int i = 0; i < count; i++) {
    char text[64];
    std::snprintf(text, sizeof text, "%s %d", what, i + 1);
    addLine(ring, text);
  }
}

// The escaped `text` member of a post, which is the last one: everything between `"text":"` and
// the closing quote of the object.
std::string textOf(const std::string& json) {
  const std::string key = "\"text\":\"";
  const size_t at = json.find(key);
  if (at == std::string::npos) return "";
  const size_t from = at + key.size();
  if (json.size() < from + 2) return "";
  return json.substr(from, json.size() - from - 2);
}

// A number member of a post.
long long numberOf(const std::string& json, const std::string& key) {
  const std::string needle = "\"" + key + "\":";
  const size_t at = json.find(needle);
  if (at == std::string::npos) return -1;
  return std::atoll(json.c_str() + at + needle.size());
}

// The follower, its ring and its seams in one place. The ring is the test's own - never
// `mm::logRing()`, which the whole suite would then share - and `storage` is what a small ring is
// made of, so that a wrap can be made to happen in a few lines.
struct Follow {
  explicit Follow(size_t ringBytes = 0) {
    if (ringBytes > 0) {
      storage.assign(ringBytes, '\0');
      EXPECT_TRUE(ring.attach(storage.data(), storage.size()));
    }
    mm::console::Followed::Seams seams;
    seams.ring = &ring;
    seams.epoch = &epochNow;
    seams.scratch = g_scratch;
    seams.scratchCap = kScratchCap;
    followed.begin(seams, 2863311530u);
  }

  // One post, or "" when the follower has nothing to send.
  std::string post() {
    const char* body = nullptr;
    size_t len = 0;
    if (!followed.logToPost(body, len)) return "";
    EXPECT_NE(body, nullptr);
    EXPECT_GT(len, 0u);
    return std::string(body, len);
  }

  std::vector<char> storage;
  mm::LogRing ring;
  mm::console::Followed followed;
};

// What the log wrote while a case ran: a sink of this suite's own, so that "writes no line" is a
// count and not a promise.
std::vector<std::string>* g_lines = nullptr;
void collectSink(const char* line, size_t len) {
  if (g_lines != nullptr) g_lines->emplace_back(line, len);
}

struct LogCapture {
  explicit LogCapture(mm::LogLevel level = mm::LogLevel::Debug) {
    g_lines = &lines;
    mm::logBegin(nullptr, nullptr);
    mm::logSetLevel(level);
    mm::logSetSink(&collectSink);
  }
  ~LogCapture() {
    mm::logSetSink(nullptr);
    g_lines = nullptr;
  }
  std::string text() const {
    std::string all;
    for (const std::string& l : lines) all += l;
    return all;
  }
  std::vector<std::string> lines;
};

}  // namespace

// ---- the ring's numbering (agent/LogRing.h) --------------------------------------------------

TEST(TheRingsLines, EveryLineHasANumberFromOneAndTheOldestHeldIsKnown) {
  mm::LogRing ring;
  EXPECT_EQ(ring.lines(), 0u);
  EXPECT_EQ(ring.firstHeldLine(), 0u) << "an empty ring holds no line";
  addLines(ring, 3);
  EXPECT_EQ(ring.lines(), 3u);
  EXPECT_EQ(ring.firstHeldLine(), 1u);
  EXPECT_EQ(ring.dropped(), 0u);
}

TEST(TheRingsLines, TheWholeLinesFromANumberOnAreHandedOverOldestFirst) {
  mm::LogRing ring;
  addLines(ring, 3);
  char out[512];
  uint32_t first = 0;
  uint32_t lines = 0;
  size_t n = ring.copyLinesFrom(1, out, sizeof out, first, lines);
  EXPECT_EQ(first, 1u);
  EXPECT_EQ(lines, 3u);
  EXPECT_NE(std::string(out, n).find("line 1"), std::string::npos);
  EXPECT_NE(std::string(out, n).find("line 3"), std::string::npos);

  // From the middle: the two after it, and nothing of the one before.
  n = ring.copyLinesFrom(2, out, sizeof out, first, lines);
  EXPECT_EQ(first, 2u);
  EXPECT_EQ(lines, 2u);
  EXPECT_EQ(std::string(out, n).find("line 1"), std::string::npos);

  // Past the newest: nothing at all, and the number asked for comes back, so that a follower
  // counts nothing lost for lines that were never written.
  n = ring.copyLinesFrom(4, out, sizeof out, first, lines);
  EXPECT_EQ(n, 0u);
  EXPECT_EQ(lines, 0u);
  EXPECT_EQ(first, 4u);
}

TEST(TheRingsLines, WholeLinesOnlyAndTheRestGoesInTheNextCall) {
  mm::LogRing ring;
  addLines(ring, 4);  // four lines of 22 bytes each
  char out[64];
  uint32_t first = 0;
  uint32_t lines = 0;
  const size_t n = ring.copyLinesFrom(1, out, sizeof out, first, lines);
  EXPECT_GT(lines, 0u);
  EXPECT_LT(lines, 4u) << "a 64-byte buffer cannot hold four lines";
  EXPECT_EQ(std::string(out, n).back(), '\n') << "nothing is ever handed over half";

  // And the next call carries on where this one stopped.
  uint32_t second = 0;
  uint32_t more = 0;
  ring.copyLinesFrom(first + lines, out, sizeof out, second, more);
  EXPECT_EQ(second, first + lines);
  EXPECT_GT(more, 0u);
}

TEST(TheRingsLines, ALineWithNoNewlineYetIsNotAWholeLine) {
  mm::LogRing ring;
  addLines(ring, 1);
  ring.add("half a line with no ending");
  char out[512];
  uint32_t first = 0;
  uint32_t lines = 0;
  const size_t n = ring.copyLinesFrom(1, out, sizeof out, first, lines);
  EXPECT_EQ(lines, 1u) << "the finished line goes and the unfinished one waits";
  EXPECT_EQ(std::string(out, n).find("half a line"), std::string::npos);
}

TEST(TheRingsLines, AWrappedRingCountsTheLinesItOverwroteAndStartsAtAWholeOne) {
  std::vector<char> storage(128, '\0');
  mm::LogRing ring;
  ASSERT_TRUE(ring.attach(storage.data(), storage.size()));
  EXPECT_EQ(ring.capacity(), 128u);
  addLines(ring, 20);  // far more than 128 bytes
  EXPECT_TRUE(ring.wrapped());
  EXPECT_EQ(ring.lines(), 20u);
  EXPECT_GT(ring.dropped(), 0u);
  const uint32_t oldest = ring.firstHeldLine();
  EXPECT_GT(oldest, 1u) << "the first lines are gone";

  char out[256];
  uint32_t first = 0;
  uint32_t lines = 0;
  const size_t n = ring.copyLinesFrom(1, out, sizeof out, first, lines);
  EXPECT_EQ(first, oldest) << "a reader asking for line 1 is told where the ring really starts";
  const std::string text(out, n);
  EXPECT_EQ(text.rfind("[17:40:", 0), 0u) << "and it starts at a line boundary: " << text.substr(0, 16);
  EXPECT_EQ(text.find("line 1\r\n"), std::string::npos) << "the oldest lines are not there";
}

// ---- where the ring's storage comes from (src/platform/LogStorage.h) -------------------------

namespace {

// The seam the board fills with heap_caps_malloc(..., MALLOC_CAP_SPIRAM): here it is a block of
// the test's own, which stands for PSRAM exactly as far as this end can tell - what makes it PSRAM
// on a board is the one line of src/main.cpp the rail below reads.
std::vector<char>* g_psram = nullptr;
int g_psramAsked = 0;
size_t g_psramAskedFor = 0;

void* psramStandIn(size_t bytes) {
  g_psramAsked++;
  g_psramAskedFor = bytes;
  if (g_psram == nullptr) return nullptr;
  g_psram->assign(bytes, '\0');
  return g_psram->data();
}

mm::observer::BoardProfile withPsram(bool psram) {
  mm::observer::BoardProfile profile = psram ? mm::observer::kHeltecV4 : mm::observer::kHeltecV3;
  EXPECT_EQ(profile.psram, psram);
  return profile;
}

}  // namespace

TEST(TheRingsStorage, OnABoardWithNoPsramItIsFourKilobytesOfStaticRamAndNothingIsAsked) {
  LogCapture log;
  g_psram = nullptr;
  g_psramAsked = 0;
  mm::LogRing ring;
  const mm::observer::BoardProfile v3 = withPsram(false);
  EXPECT_EQ(mm::platform::attachLogRing(ring, v3, &psramStandIn), mm::LogRing::kCapacity);
  EXPECT_EQ(ring.capacity(), 4096u) << "a V3's ring is what it always was";
  EXPECT_EQ(g_psramAsked, 0) << "nothing is asked of a board that has no PSRAM";
  EXPECT_TRUE(log.lines.empty()) << "and nothing is said about it: " << log.text();
}

TEST(TheRingsStorage, OnABoardWithPsramItIsSixtyFourKilobytesAndNotOneByteOfTheInternalHeap) {
  LogCapture log;
  std::vector<char> block;
  g_psram = &block;
  g_psramAsked = 0;
  g_psramAskedFor = 0;
  mm::LogRing ring;
  addLines(ring, 3);  // the boot's first lines, written before the storage was taken
  const mm::observer::BoardProfile v4 = withPsram(true);
  EXPECT_EQ(mm::platform::attachLogRing(ring, v4, &psramStandIn), mm::platform::kPsramLogRingBytes);
  EXPECT_EQ(ring.capacity(), 64u * 1024u);
  EXPECT_EQ(g_psramAsked, 1) << "asked once, at start";
  EXPECT_EQ(g_psramAskedFor, 64u * 1024u);
  EXPECT_EQ(ring.lines(), 3u) << "and what was logged before it is carried over";
  char out[512];
  uint32_t first = 0;
  uint32_t lines = 0;
  const size_t n = ring.copyLinesFrom(1, out, sizeof out, first, lines);
  EXPECT_EQ(lines, 3u);
  EXPECT_NE(std::string(out, n).find("line 1"), std::string::npos);
  EXPECT_NE(log.text().find("the ring is 65536 bytes in PSRAM"), std::string::npos) << log.text();

  // And the bytes really are the seam's block and not the ring's own four kilobytes.
  addLines(ring, 1);
  EXPECT_NE(std::string(block.data(), block.size()).find("line 1"), std::string::npos);

  g_psram = nullptr;
}

TEST(TheRingsStorage, APsramBlockThatCannotBeHadLeavesTheStaticRingAndOneWarnLine) {
  LogCapture log;
  g_psram = nullptr;  // the allocator answers nullptr
  g_psramAsked = 0;
  mm::LogRing ring;
  const mm::observer::BoardProfile m7 = withPsram(true);
  EXPECT_EQ(mm::platform::attachLogRing(ring, m7, &psramStandIn), mm::LogRing::kCapacity);
  EXPECT_EQ(ring.capacity(), 4096u);
  EXPECT_EQ(g_psramAsked, 1);
  ASSERT_EQ(log.lines.size(), 1u) << "one line, not one a boot: " << log.text();
  EXPECT_NE(log.text().find("could not be had for the log"), std::string::npos) << log.text();
  // And the board is a board whose log still works.
  addLines(ring, 2);
  EXPECT_EQ(ring.firstHeldLine(), 1u);
}

// The one line that makes it PSRAM on a board, read where it is written: the internal heap is
// never asked for the log's sixty-four kilobytes, which is the whole reason a V4 may have them.
TEST(TheRingsStorage, TheBoardsAllocatorAsksPsramForItAndNothingElse) {
  const std::string main = readFile(fs::path(PROJECT_DIR) / "src/main.cpp");
  ASSERT_FALSE(main.empty());
  const size_t at = main.find("void* psramForTheLog(size_t bytes) {");
  ASSERT_NE(at, std::string::npos) << "the board's allocator for the log ring is gone";
  const std::string body = main.substr(at, main.find("\n}\n", at) - at);
  EXPECT_NE(body.find("MALLOC_CAP_SPIRAM"), std::string::npos) << body;
  EXPECT_NE(body.find("psramFound()"), std::string::npos) << body;
  EXPECT_NE(body.find("BOARD_HAS_PSRAM"), std::string::npos) << body;
  EXPECT_EQ(body.find("MALLOC_CAP_INTERNAL"), std::string::npos) << body;
  // And `heap_caps_malloc` is the one allocation in it: a plain `malloc` or Arduino's `ps_malloc`
  // would both take the block from wherever this build happened to put the default heap.
  EXPECT_NE(body.find("heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM"), std::string::npos) << body;
  // And it is handed to the one function that decides, with the board's own profile beside it.
  EXPECT_NE(main.find("mm::platform::attachLogRing(mm::logRing(), mm::observer::boardProfile(), &psramForTheLog);"),
            std::string::npos);
}

// ---- the follow (src/console/Followed.h) -----------------------------------------------------

// A board nobody follows posts nothing to the route, whatever its log says. This is the one that
// matters most: a stream nobody asked for would be a call every heartbeat for ever.
TEST(AFollow, ABoardNobodyFollowsPostsNothing) {
  Follow f;
  EXPECT_TRUE(f.followed.canFollowLog()) << "this build can follow its log";
  EXPECT_FALSE(f.followed.following());
  addLines(f.ring, 50);
  EXPECT_EQ(f.post(), "");
  EXPECT_EQ(f.followed.cursor(), 0u);

  // And a reply that says `false` is not the start of one either.
  f.followed.onFollowLog(false);
  EXPECT_EQ(f.post(), "");
}

// It starts at the oldest line the ring holds, and the lines go out oldest first.
TEST(AFollow, ItStartsAtTheOldestLineHeldAndSendsTheLinesInOrder) {
  Follow f;
  addLines(f.ring, 3);
  f.followed.onFollowLog(true);
  EXPECT_TRUE(f.followed.following());
  EXPECT_EQ(f.followed.cursor(), 1u);

  const std::string body = f.post();
  ASSERT_FALSE(body.empty());
  EXPECT_EQ(numberOf(body, "run"), 2863311530LL);
  EXPECT_EQ(numberOf(body, "first"), 1);
  EXPECT_EQ(numberOf(body, "lost"), 0);
  const std::string text = textOf(body);
  EXPECT_LT(text.find("line 1"), text.find("line 2"));
  EXPECT_LT(text.find("line 2"), text.find("line 3"));
  EXPECT_NE(body.find("\"at\":\"2026-12-16T17:40:12Z\""), std::string::npos) << body;

  // Nothing is sent twice: the cursor moves when the server has taken them.
  f.followed.onLogPosted(true, false, false);
  EXPECT_EQ(f.followed.cursor(), 4u);
  EXPECT_EQ(f.post(), "") << "nothing new to send";

  // And the next line goes on its own, numbered from where the last post ended.
  addLines(f.ring, 1, "later");
  const std::string second = f.post();
  ASSERT_FALSE(second.empty());
  EXPECT_EQ(numberOf(second, "first"), 4);
  EXPECT_EQ(textOf(second).find("line"), std::string::npos) << textOf(second);
  EXPECT_NE(textOf(second).find("later 1"), std::string::npos) << textOf(second);
}

// 200, then a call that did not go through, then 200: every line arrives once and in order.
TEST(AFollow, EveryLineArrivesOnceAndInOrderAcrossAPostThatDidNotGoThrough) {
  Follow f;
  addLines(f.ring, 2);
  f.followed.onFollowLog(true);

  const std::string first = f.post();
  ASSERT_FALSE(first.empty());
  EXPECT_EQ(numberOf(first, "first"), 1);
  f.followed.onLogPosted(true, false, false);  // 200

  addLines(f.ring, 2, "second");
  const std::string lost = f.post();
  ASSERT_FALSE(lost.empty());
  EXPECT_EQ(numberOf(lost, "first"), 3);
  f.followed.onLogPosted(false, false, false);  // 503: not taken, nothing said about the body
  EXPECT_EQ(f.followed.cursor(), 3u) << "the cursor did not move";

  const std::string again = f.post();
  ASSERT_FALSE(again.empty());
  EXPECT_EQ(numberOf(again, "first"), 3) << "the same lines go again";
  EXPECT_EQ(textOf(again), textOf(lost));
  EXPECT_EQ(numberOf(again, "lost"), 0) << "the ring still held them, so nothing was lost";
  f.followed.onLogPosted(true, false, false);  // 200

  EXPECT_EQ(f.followed.linesSent(), 4u) << "four lines, each taken once";
  EXPECT_EQ(f.post(), "");
}

// A ring that wrapped past the cursor: the lines it overwrote are counted, named in the next post
// that goes, and forgotten once that post has been taken.
TEST(AFollow, AWrappedRingGivesLostEqualToTheLinesItOverwrote) {
  Follow f(256);  // a small ring, so that a wrap is a few lines away
  addLines(f.ring, 2);
  f.followed.onFollowLog(true);
  ASSERT_EQ(f.followed.cursor(), 1u);

  // Enough lines to push the first ones out while nothing was posted.
  addLines(f.ring, 30, "flood");
  const uint32_t oldest = f.ring.firstHeldLine();
  ASSERT_GT(oldest, 1u);
  const std::string body = f.post();
  ASSERT_FALSE(body.empty());
  EXPECT_EQ(numberOf(body, "first"), static_cast<long long>(oldest));
  EXPECT_EQ(numberOf(body, "lost"), static_cast<long long>(oldest - 1))
      << "every line between the cursor and the oldest one held";
  f.followed.onLogPosted(true, false, false);
  EXPECT_EQ(f.followed.lost(), 0u) << "counted since the last post that was taken";
}

// A reply without `follow` ends it: nothing more is posted and where it had got to is forgotten,
// so that a later follow starts at the oldest line the ring holds by then.
TEST(AFollow, AReplyWithoutFollowEndsItAndALaterOneStartsAtTheOldestLineHeld) {
  Follow f;
  addLines(f.ring, 2);
  f.followed.onFollowLog(true);
  ASSERT_FALSE(f.post().empty());
  f.followed.onLogPosted(true, false, false);

  f.followed.onFollowLog(false);
  EXPECT_FALSE(f.followed.following());
  EXPECT_EQ(f.followed.cursor(), 0u) << "it forgot where it was";
  addLines(f.ring, 2, "while nobody watched");
  EXPECT_EQ(f.post(), "") << "a board nobody follows posts nothing";

  f.followed.onFollowLog(true);
  EXPECT_EQ(f.followed.cursor(), 1u) << "the oldest line the ring still holds";
  const std::string body = f.post();
  ASSERT_FALSE(body.empty());
  EXPECT_EQ(numberOf(body, "first"), 1);
  EXPECT_EQ(numberOf(body, "lost"), 0) << "nothing was lost: the ring held all four";
  EXPECT_NE(textOf(body).find("while nobody watched 1"), std::string::npos);
}

// The 409: nobody is following. The same as a reply that did not say it.
TEST(AFollow, TheFourOhNineEndsItExactlyAsAReplyWithoutFollowDoes) {
  Follow f;
  addLines(f.ring, 2);
  f.followed.onFollowLog(true);
  ASSERT_FALSE(f.post().empty());
  f.followed.onLogPosted(false, true, false);  // 409
  EXPECT_FALSE(f.followed.following());
  EXPECT_EQ(f.followed.cursor(), 0u);
  addLines(f.ring, 1, "after");
  EXPECT_EQ(f.post(), "") << "nothing more goes until a reply says so again";
}

// The 400: a field over its bound, with nothing stored. Those lines are dropped and counted as
// lost, and the follow goes on with the next ones - the same bytes would earn the same answer.
TEST(AFollow, TheFourHundredDropsThoseLinesAndCountsThemLost) {
  Follow f;
  addLines(f.ring, 2);
  f.followed.onFollowLog(true);
  const std::string body = f.post();
  ASSERT_FALSE(body.empty());
  f.followed.onLogPosted(false, false, true);  // 400
  EXPECT_TRUE(f.followed.following()) << "the follow is not over; those two lines are";
  EXPECT_EQ(f.followed.cursor(), 3u);
  EXPECT_EQ(f.followed.lost(), 2u);

  addLines(f.ring, 1, "next");
  const std::string after = f.post();
  ASSERT_FALSE(after.empty());
  EXPECT_EQ(numberOf(after, "first"), 3);
  EXPECT_EQ(numberOf(after, "lost"), 2) << "the dropped lines are named in the next post";
  f.followed.onLogPosted(true, false, false);
  EXPECT_EQ(f.followed.lost(), 0u);
}

// What does not fit one post goes in the next: the bound is this board's own, under the contract's.
TEST(AFollow, WhatDoesNotFitOnePostGoesInTheNext) {
  EXPECT_LE(mm::console::kLogTextCap, mm::kMaxConsoleLogTextLen) << "the contract's ceiling";
  Follow f(8192);
  addLines(f.ring, 200);  // some 4 400 bytes of lines, more than one post carries
  f.followed.onFollowLog(true);

  const std::string first = f.post();
  ASSERT_FALSE(first.empty());
  EXPECT_LE(textOf(first).size(), mm::console::kLogTextCap + 400) << "escaping aside, the text is bounded";
  f.followed.onLogPosted(true, false, false);
  const uint32_t after = f.followed.cursor();
  EXPECT_GT(after, 1u);
  EXPECT_LT(after, 201u) << "one post did not carry all two hundred lines";

  const std::string second = f.post();
  ASSERT_FALSE(second.empty());
  EXPECT_EQ(numberOf(second, "first"), static_cast<long long>(after)) << "the next post starts after the first";
  f.followed.onLogPosted(true, false, false);
  EXPECT_EQ(numberOf(second, "lost"), 0) << "nothing was lost: it was only the post's size";
}

// Deliverable 5, at this end of the seam: a follow that is going through writes **no** log line,
// at any level. The loop's own hundred turns are test/test_loop's.
TEST(AFollow, APostThatIsTakenWritesNoLogLineAtAnyLevel) {
  LogCapture log(mm::LogLevel::Debug);
  Follow f;
  f.followed.onFollowLog(true);
  for (int i = 0; i < 100; i++) {
    addLines(f.ring, 1, "turn");
    ASSERT_FALSE(f.post().empty()) << i;
    f.followed.onLogPosted(true, false, false);
  }
  EXPECT_EQ(f.followed.linesSent(), 100u);
  EXPECT_TRUE(log.lines.empty()) << "a line per post would be a line to post: " << log.text();
}

// And the two lines it does write: one warn when a follow has begun to fail, one info when it is
// getting through again - once each, however many posts it takes.
TEST(AFollow, OneWarnWhenItStartsFailingAndOneInfoWhenItIsTakenAgain) {
  LogCapture log(mm::LogLevel::Debug);
  Follow f;
  f.followed.onFollowLog(true);
  for (int i = 0; i < 5; i++) {
    addLines(f.ring, 1, "turn");
    ASSERT_FALSE(f.post().empty()) << i;
    f.followed.onLogPosted(false, false, false);
  }
  EXPECT_EQ(log.lines.size(), 1u) << log.text();
  EXPECT_NE(log.text().find("is not getting through"), std::string::npos) << log.text();

  ASSERT_FALSE(f.post().empty());
  f.followed.onLogPosted(true, false, false);
  EXPECT_EQ(log.lines.size(), 2u) << log.text();
  EXPECT_NE(log.text().find("getting through again"), std::string::npos) << log.text();

  // And it goes quiet again: the next hundred posts say nothing.
  for (int i = 0; i < 100; i++) {
    addLines(f.ring, 1, "more");
    ASSERT_FALSE(f.post().empty()) << i;
    f.followed.onLogPosted(true, false, false);
  }
  EXPECT_EQ(log.lines.size(), 2u) << log.text();
}

// ---- what is sent is what the ring holds (deliverable 7) -------------------------------------

// A password is stars in the line the log formats, before any sink (agent/Credentials.h), so it is
// stars in the post: this end redacts nothing because there is nothing left to redact.
TEST(WhatIsSent, APasswordIsStarsInThePostBecauseItWasStarsInTheLine) {
  Follow f;
  // The login frame as `log.frames on` prints one (src/mesh/AgentMesh.cpp): the destination's
  // hash, our key, and one `*` per byte of the encrypted body the password made.
  std::vector<uint8_t> payload;
  payload.push_back(0xEF);
  for (int i = 0; i < 32; i++) payload.push_back(static_cast<uint8_t>(i));
  for (int i = 0; i < 18; i++) payload.push_back(0xAB);
  char hex[256];
  const size_t hexLen = mm::redactLoginPayloadHex(payload.data(), payload.size(), hex, sizeof hex);
  ASSERT_GT(hexLen, 0u);
  char line[512];
  const int n = std::snprintf(line, sizeof line, "[17:40:12] I frame tx ANON_REQ direct hdr=11 path=- payload=%s\r\n",
                              hex);
  f.ring.add(line, static_cast<size_t>(n));

  f.followed.onFollowLog(true);
  const std::string body = f.post();
  ASSERT_FALSE(body.empty());
  const std::string text = textOf(body);
  EXPECT_NE(text.find(std::string(18, '*')), std::string::npos) << "the body is stars: " << text;
  EXPECT_EQ(text.find("ab"), std::string::npos) << "not one byte of the password's cipher: " << text;
  EXPECT_NE(text.find("payload=ef00"), std::string::npos) << text;
}

// The rail: the file that builds a post reaches the ring and nothing else. A post that could be
// made of a setting, a credential or something the mesh said would be a second way for those bytes
// to leave the board, and this file is the one place to stop it.
TEST(WhatIsSent, TheFileThatBuildsAPostIncludesNoMeshNoSettingsStoreAndNoCredentials) {
  // Split, so this file does not hold what it forbids.
  const std::vector<std::string> forbidden = {
      std::string("mesh/") + "AgentMesh.h", std::string("mesh/") + "Receiver.h",
      std::string("settings/") + "Store.h",  std::string("settings/") + "Reported.h",
      std::string("settings/") + "Keys.h",   std::string("agent/") + "Credentials.h",
      std::string("agent/") + "IMesh.h",     std::string("console/") + "Console.h",
  };
  const auto includesOf = [](const std::string& text) {
    std::vector<std::string> names;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
      if (line.rfind("#include", 0) != 0) continue;
      names.push_back(line);
    }
    return names;
  };
  const auto hits = [&](const std::string& text) {
    std::vector<std::string> found;
    for (const std::string& line : includesOf(text)) {
      for (const std::string& bad : forbidden) {
        if (line.find(bad) != std::string::npos) found.push_back(line);
      }
    }
    return found;
  };

  for (const char* rel : {"src/console/Followed.h", "src/console/Followed.cpp"}) {
    const std::string text = readFile(fs::path(PROJECT_DIR) / rel);
    ASSERT_FALSE(text.empty()) << rel;
    const std::vector<std::string> found = hits(text);
    EXPECT_TRUE(found.empty()) << rel << " includes " << (found.empty() ? "" : found[0]);
  }

  // And the rule is one that fails: a planted include is caught.
  const std::string planted = readFile(fs::path(PROJECT_DIR) / "src/console/Followed.cpp") + "\n#include \"" +
                              std::string("settings/") + "Store.h\"\n";
  EXPECT_FALSE(hits(planted).empty()) << "the rail does not catch a planted include";
}

// A post is written in the one buffer a call of the uplink works in, and the follower keeps no
// buffer of its own: the lines and the body both live in that scratch, which is why this whole
// task adds not one byte of static RAM beside the ring itself (the report's deliverable 8).
TEST(WhatIsSent, ThePostIsWrittenInTheCallsOwnBufferAndTheFollowerKeepsNothing) {
  const std::string header = readFile(fs::path(PROJECT_DIR) / "src/console/Followed.h");
  ASSERT_FALSE(header.empty());
  const size_t at = header.find("class Followed final");
  ASSERT_NE(at, std::string::npos);
  const std::string body = header.substr(at);
  EXPECT_EQ(body.find("char "), std::string::npos) << "the follower holds no buffer of its own";
  EXPECT_NE(header.find("char* scratch = nullptr;"), std::string::npos) << "it is lent one";

  // And the board lends it the call's own buffer, as the console's ask and the settings report are.
  const std::string main = readFile(fs::path(PROJECT_DIR) / "src/main.cpp");
  EXPECT_NE(main.find("followSeams.scratch = mm::AgentClient::callScratch();"), std::string::npos);
  EXPECT_NE(main.find("agent.setLogFollower(&consoleFollowed);"), std::string::npos);

  // The body really is in that buffer and the text beside it, neither reaching into the other.
  Follow f;
  addLines(f.ring, 4);
  f.followed.onFollowLog(true);
  const char* bodyPtr = nullptr;
  size_t len = 0;
  ASSERT_TRUE(f.followed.logToPost(bodyPtr, len));
  EXPECT_EQ(bodyPtr, g_scratch);
  EXPECT_LE(len, kScratchCap - mm::console::kLogTextCap);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
