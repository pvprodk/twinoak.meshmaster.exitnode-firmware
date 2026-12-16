// What the heap had at each mark of the start, as a person reads it (task p1.32-92).
//
// On 16 December Risskov - a Heltec V3 - had 38 172 bytes of free heap half a minute after a
// power-on, where `docs/observer.md` has the same board at 120 392 on 2 November, and its
// `min ever` was already 10 828: under the 16 384 the observer's gate exists to keep. The start
// alone had taken it there, and nothing the board could say named which part of the start.
//
// So it says. Six marks, read through one seam - `ESP.getFreeHeap()` and `ESP.getMaxAllocHeap()`
// on a board, this test's own figures here - and printed as one `boot` line of `status`, exactly
// as src/platform/LoopStack.h's two numbers are. The tests at the end of this file walk
// src/main.cpp: which function takes which mark, in which order, and that the line is formatted
// nowhere but that one function. A figure a person reads at the window and a figure a test holds
// have to be the same figure.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "platform/BootMarks.h"

#ifndef PROJECT_DIR
#error "PROJECT_DIR must be defined; platformio.ini's [env:native] does it"
#endif

namespace {

using mm::platform::BootMark;

// What the scripted seam answers with, and how many times it was asked.
mm::platform::HeapReading scripted;
int reads = 0;

mm::platform::HeapReading readScripted() {
  reads++;
  return scripted;
}

void beginWith(uint32_t freeBytes, uint32_t largest) {
  mm::platform::forgetBootMarks();
  reads = 0;
  scripted.freeBytes = freeBytes;
  scripted.largestBlock = largest;
  mm::platform::readBootHeapWith(&readScripted);
}

std::string lineNow() {
  char out[256] = {0};
  mm::platform::bootLine(out, sizeof out);
  return std::string(out);
}

std::string fileText(const std::string& relative) {
  std::ifstream in(std::filesystem::path(PROJECT_DIR) / relative, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

size_t occurrences(const std::string& haystack, const std::string& needle) {
  size_t n = 0;
  for (size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, at + 1)) n++;
  return n;
}

// One function of src/main.cpp, from its signature to the closing brace in the first column, as
// test/test_loop_stack reads one. Empty when there is no such function, which every caller
// asserts on: a renamed function must not quietly pass these tests.
std::string functionBody(const std::string& text, const std::string& signature) {
  const size_t at = text.find(signature);
  if (at == std::string::npos) return std::string();
  const size_t end = text.find("\n}\n", at);
  return end == std::string::npos ? text.substr(at) : text.substr(at, end - at);
}

}  // namespace

TEST(TheBootLine, SaysNothingMeasuredBeforeAnyMarkIsTaken) {
  mm::platform::forgetBootMarks();
  EXPECT_EQ("nothing measured yet", lineNow());
}

// A board with no seam set takes no mark at all, which is a host's default: nothing invents a
// figure.
TEST(TheBootLine, TakesNoMarkWithNoSeamAtAll) {
  mm::platform::forgetBootMarks();
  mm::platform::markBoot(BootMark::SettingsOpen);
  EXPECT_EQ("nothing measured yet", lineNow());
  EXPECT_FALSE(mm::platform::bootMark(BootMark::SettingsOpen).taken);
}

TEST(TheBootLine, NamesEveryMarkAndSaysNotYetForTheOnesTheBoardHasNotReached) {
  beginWith(310284, 204788);
  mm::platform::markBoot(BootMark::SettingsOpen);
  EXPECT_EQ(
      "free/largest block: settings 310284/204788, mesh not yet, wifi not yet, uplink not yet, "
      "slot 1 not yet, slot 2 not yet",
      lineNow());
}

// The line Risskov would print: the six marks of a start that got both slots up.
TEST(TheBootLine, ReadsAsOneLineWithEveryMarkTaken) {
  beginWith(310284, 204788);
  mm::platform::markBoot(BootMark::SettingsOpen);
  scripted.freeBytes = 198432;
  scripted.largestBlock = 110592;
  mm::platform::markBoot(BootMark::MeshBegun);
  scripted.freeBytes = 142000;
  scripted.largestBlock = 90000;
  mm::platform::markBoot(BootMark::WifiStarted);
  scripted.freeBytes = 120392;
  scripted.largestBlock = 102388;
  mm::platform::markBoot(BootMark::UplinkHandshook);
  scripted.freeBytes = 100924;
  scripted.largestBlock = 86004;
  mm::platform::markBoot(BootMark::Slot1Connected);
  scripted.freeBytes = 81456;
  scripted.largestBlock = 70000;
  mm::platform::markBoot(BootMark::Slot2Connected);
  EXPECT_EQ(
      "free/largest block: settings 310284/204788, mesh 198432/110592, wifi 142000/90000, "
      "uplink 120392/102388, slot 1 100924/86004, slot 2 81456/70000",
      lineNow());
}

// **A mark is the first reading and no other.** A slot that drops and connects again an hour
// later must not rewrite what the start had, which is the whole point of the line.
TEST(TheBootLine, KeepsTheFirstReadingOfAMarkAndTheSeamIsNotAskedAgain) {
  beginWith(100924, 86004);
  mm::platform::markBoot(BootMark::Slot1Connected);
  EXPECT_EQ(1, reads);
  scripted.freeBytes = 40000;
  scripted.largestBlock = 20000;
  mm::platform::markBoot(BootMark::Slot1Connected);
  EXPECT_EQ(1, reads) << "a mark already taken does not read the heap again";
  EXPECT_EQ(100924u, mm::platform::bootMark(BootMark::Slot1Connected).freeBytes);
  EXPECT_NE(std::string::npos, lineNow().find("slot 1 100924/86004"));
}

// The marks are read in the order they are printed, whichever order a board happens to take them
// in: a board whose radio failed takes `mesh` with the rest and a board with one slot never takes
// `slot 2`.
TEST(TheBootLine, PrintsTheMarksInTheOrderOfTheStartWhateverOrderTheyWereTakenIn) {
  beginWith(50000, 40000);
  mm::platform::markBoot(BootMark::Slot2Connected);
  scripted.freeBytes = 310284;
  scripted.largestBlock = 204788;
  mm::platform::markBoot(BootMark::SettingsOpen);
  const std::string line = lineNow();
  EXPECT_LT(line.find("settings 310284/204788"), line.find("slot 2 50000/40000"));
  EXPECT_NE(std::string::npos, line.find("slot 1 not yet"));
}

// A board whose heap is nearly gone is the one a person has to be able to read, so the small
// figures and the whole range of them are held here as well.
TEST(TheBootLine, ReadsTheSameWhateverTheFiguresAre) {
  beginWith(0, 0);
  mm::platform::markBoot(BootMark::SettingsOpen);
  EXPECT_NE(std::string::npos, lineNow().find("settings 0/0"));
  beginWith(4294967295u, 4294967295u);
  mm::platform::markBoot(BootMark::UplinkHandshook);
  EXPECT_NE(std::string::npos, lineNow().find("uplink 4294967295/4294967295"));
}

// A short buffer is cut and still NUL-terminated: the line is printed from a caller's own array.
TEST(TheBootLine, FitsWhateverBufferItIsGiven) {
  beginWith(310284, 204788);
  mm::platform::markBoot(BootMark::SettingsOpen);
  char out[24] = {0};
  mm::platform::bootLine(out, sizeof out);
  EXPECT_EQ(std::string("free/largest block: set"), std::string(out)) << "twenty-three characters and a NUL";
  char one[1] = {'x'};
  mm::platform::bootLine(one, sizeof one);
  EXPECT_STREQ("", one);
  char none[8] = {0};
  mm::platform::bootLine(none, 0);
  EXPECT_STREQ("", none);
}

// An index no mark has answers an untaken mark rather than reading past the array.
TEST(TheBootLine, AMarkOutsideTheSixIsNotRead) {
  beginWith(310284, 204788);
  const mm::platform::HeapAt& none = mm::platform::bootMark(static_cast<BootMark>(99));
  EXPECT_FALSE(none.taken);
  mm::platform::markBoot(static_cast<BootMark>(99));
  EXPECT_EQ(0, reads);
  EXPECT_EQ("nothing measured yet", lineNow());
}

// ---- and the board's half of it, as a walk over src/main.cpp ---------------------------------

// **`status` prints it, once, under the `heap` line and above the `stack` line.** That order is
// what makes the three readable together: what the board has now, what it had at each mark of the
// start, and what is left of the task they all ran on.
TEST(TheBootLine, StatusPrintsItUnderTheHeapLine) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty()) << "src/main.cpp could not be read";
  const std::string status = functionBody(main, "void printStatus(Stream& out) {");
  ASSERT_FALSE(status.empty()) << "src/main.cpp has no printStatus(Stream&)";
  EXPECT_EQ(1u, occurrences(status, "bootLine(")) << "`status` prints the line from the one function that forms it";
  EXPECT_EQ(1u, occurrences(status, "\"boot      %s\\r\\n\""))
      << "under a `boot` prefix aligned with every other line of `status`";
  const size_t heap = status.find("\"heap      free %lu");
  const size_t boot = status.find("\"boot      %s\\r\\n\"");
  const size_t stack = status.find("\"stack     %s\\r\\n\"");
  ASSERT_NE(std::string::npos, heap) << "`status` has no `heap` line";
  ASSERT_NE(std::string::npos, stack) << "`status` has no `stack` line";
  EXPECT_LT(heap, boot) << "the `boot` line comes under the `heap` line";
  EXPECT_LT(boot, stack) << "and above the loop task's `stack` line";
  EXPECT_EQ(1u, occurrences(main, "bootLine(")) << "one caller, and the line is formatted nowhere else";
}

// The seam is the heap functions the observer's gate reads, and no second reading of the heap.
TEST(TheBootLine, TheSeamIsTheSameTwoFunctionsTheGateReads) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty());
  const std::string reader = functionBody(main, "mm::platform::HeapReading bootHeapReading() {");
  ASSERT_FALSE(reader.empty()) << "src/main.cpp has no bootHeapReading()";
  EXPECT_NE(std::string::npos, reader.find("r.freeBytes = heapFree();"))
      << "the free heap is the one the observer's Environment reads";
  EXPECT_NE(std::string::npos, reader.find("r.largestBlock = heapLargestBlock();"))
      << "and so is the largest block";
  EXPECT_EQ(1u, occurrences(main, "readBootHeapWith(")) << "the seam is set in one place";
}

// **Each of the six marks is taken exactly once in src/main.cpp**, and the three of the start that
// happen inside `setup()` are taken in the order the line prints them.
TEST(TheBootLine, TheSixMarksAreTakenOnceEachAndInOrder) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty());
  for (const char* mark : {"BootMark::SettingsOpen", "BootMark::MeshBegun", "BootMark::WifiStarted",
                           "BootMark::UplinkHandshook", "BootMark::Slot1Connected", "BootMark::Slot2Connected"}) {
    EXPECT_EQ(1u, occurrences(main, mark)) << mark << " is taken in exactly one place";
  }
  const std::string setup = functionBody(main, "\nvoid setup() {");
  ASSERT_FALSE(setup.empty()) << "src/main.cpp has no setup()";
  const size_t seam = setup.find("readBootHeapWith(&bootHeapReading);");
  const size_t settings = setup.find("BootMark::SettingsOpen");
  const size_t mesh = setup.find("BootMark::MeshBegun");
  const size_t wifi = setup.find("BootMark::WifiStarted");
  ASSERT_NE(std::string::npos, seam) << "setup() never sets the seam, so no mark is ever taken";
  ASSERT_NE(std::string::npos, settings);
  ASSERT_NE(std::string::npos, mesh);
  ASSERT_NE(std::string::npos, wifi);
  EXPECT_LT(seam, settings) << "the seam is set before the first mark";
  EXPECT_LT(settings, mesh);
  EXPECT_LT(mesh, wifi);
  EXPECT_NE(std::string::npos, setup.find("settings.begin()"));
  EXPECT_LT(setup.find("settings.begin()"), settings) << "the first mark is taken once the settings are open";
  EXPECT_LT(setup.find("the_mesh.begin();"), mesh) << "the second once MeshCore has begun";
  EXPECT_LT(setup.find("wifi.begin(settings);"), wifi) << "the third once the link has been started";
}

// The last three are taken where both the main loop and the job pump reach them: the first call
// of all can be a heartbeat made inside a long job.
TEST(TheBootLine, TheLastThreeMarksAreTakenWhereTheLoopAndTheJobPumpBothReachThem) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty());
  const std::string hand = functionBody(main, "void handUplinkToObserver() {");
  ASSERT_FALSE(hand.empty()) << "src/main.cpp has no handUplinkToObserver()";
  EXPECT_NE(std::string::npos, hand.find("BootMark::UplinkHandshook"));
  EXPECT_NE(std::string::npos, hand.find("BootMark::Slot1Connected"));
  EXPECT_NE(std::string::npos, hand.find("BootMark::Slot2Connected"));
  EXPECT_NE(std::string::npos, hand.find("server.line().counters().handshakes > 0"))
      << "the uplink's mark is its first handshake, counted by KeepAlive and nothing else";
  EXPECT_NE(std::string::npos, hand.find("observer.slotsConnected() >= 1"));
  EXPECT_NE(std::string::npos, hand.find("observer.slotsConnected() >= 2"));
  EXPECT_EQ(2u, occurrences(main, "handUplinkToObserver();"))
      << "called from the main loop and from the job pump, as it has been since task p1.8-31";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
