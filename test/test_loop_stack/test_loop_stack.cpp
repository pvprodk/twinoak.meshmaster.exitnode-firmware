// The loop task's stack, as a person reads it (task p1.17-65).
//
// 0.7.3 did not start: three copies of an update's record did not fit the 8 192 bytes the Arduino
// core's loop task had. The task has 16 384 now, and the board says at boot and in `status` how
// much of them was never used - because nobody had ever measured it, and because the number
// falling is the warning that the next deep call is the one that does not fit.
//
// All three lines are one function's words (src/platform/LoopStack.h), over a seam that is the
// configuration and FreeRTOS on a board and this test's own figures here - the boot's line, the
// `stack` line of `status`, and the first of the three `stack` lines of `get mqtt.status`. Task 65
// wrote the second of those into `get mqtt.status` alone while its words said `status`, and
// Thomas typed `status` on 20 November and found nothing (task p1.18-67), so the tests at the end
// of this file walk src/main.cpp command by command: which command prints which line, and the two
// numbers formatted nowhere but that one function. Two lines that could drift apart are two lines
// a person cannot compare, and a line the words promise and no command prints is worse than
// either.
//
// **And since task p1.32-94, a task whose stack runs low says so.** Slot 1 of Risskov had 1 716
// bytes of its 6 144 free at the least a minute after a start on 16 December, and the only way to
// know was to type `get mqtt.status` and read it. `StackWatch` is the one warn line a task gets
// when its least-ever-free falls under a kilobyte - once, and not again, because the figure only
// falls - and the cases for it are at the end of this file, behind the same kind of seam.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "platform/LoopStack.h"

#ifndef PROJECT_DIR
#error "PROJECT_DIR must be defined; platformio.ini's [env:native] does it"
#endif

namespace {

// What the scripted seam answers with. A function pointer is the seam, so the figures live here.
mm::platform::LoopStack scripted;

mm::platform::LoopStack readScripted() { return scripted; }

std::string lineNow() {
  char out[96] = {0};
  mm::platform::loopStackLine(out, sizeof out);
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
// test_receiver reads a function of the pinned MeshCore. Empty when there is no such function,
// which every caller asserts on: a renamed command must not quietly pass these tests.
std::string functionBody(const std::string& text, const std::string& signature) {
  const size_t at = text.find(signature);
  if (at == std::string::npos) return std::string();
  const size_t end = text.find("\n}\n", at);
  return end == std::string::npos ? text.substr(at) : text.substr(at, end - at);
}

}  // namespace

TEST(TheLoopStackLine, SaysTheSizeAndTheLeastEverFree) {
  scripted = mm::platform::LoopStack();
  scripted.sizeBytes = 16384;
  scripted.leastEverFree = 11240;
  mm::platform::readLoopStackWith(&readScripted);
  EXPECT_EQ("loop task: 16384 bytes, the least ever free 11240", lineNow());
}

TEST(TheLoopStackLine, SaysTheSizeAloneUntilSomethingHasBeenMeasured) {
  scripted = mm::platform::LoopStack();
  scripted.sizeBytes = 16384;
  mm::platform::readLoopStackWith(&readScripted);
  EXPECT_EQ("loop task: 16384 bytes; nothing measured yet", lineNow());
}

TEST(TheLoopStackLine, SaysNothingMeasuredWithNoSeamAtAll) {
  mm::platform::readLoopStackWith(nullptr);
  EXPECT_EQ("loop task: nothing measured yet", lineNow());
}

// A board whose stack is nearly gone is the one a person has to be able to read, so the small
// numbers are the ones held here as well.
TEST(TheLoopStackLine, ReadsTheSameWhateverTheFiguresAre) {
  scripted = mm::platform::LoopStack();
  scripted.sizeBytes = 16384;
  scripted.leastEverFree = 96;
  mm::platform::readLoopStackWith(&readScripted);
  EXPECT_EQ("loop task: 16384 bytes, the least ever free 96", lineNow());

  scripted.sizeBytes = 8192;
  scripted.leastEverFree = 4294967295u;  // the whole range of the figure FreeRTOS gives
  EXPECT_EQ("loop task: 8192 bytes, the least ever free 4294967295", lineNow());
}

// A short buffer is cut and still NUL-terminated: the line is printed from a caller's own array.
TEST(TheLoopStackLine, FitsWhateverBufferItIsGiven) {
  scripted = mm::platform::LoopStack();
  scripted.sizeBytes = 16384;
  scripted.leastEverFree = 11240;
  mm::platform::readLoopStackWith(&readScripted);
  char out[12] = {0};
  mm::platform::loopStackLine(out, sizeof out);
  EXPECT_EQ(std::string("loop task: "), std::string(out)) << "eleven characters and a NUL";
  char one[1] = {'x'};
  mm::platform::loopStackLine(one, sizeof one);
  EXPECT_STREQ("", one);
}

// The boot's line, `status`' line and `get mqtt.status`' first line are the same words, because
// there is one function and three callers of it. A fourth place formatting either number is what
// this refuses.
TEST(TheLoopStackLine, TheBootAndStatusPrintItFromTheOneFunction) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty()) << "src/main.cpp could not be read";
  EXPECT_EQ(3u, occurrences(main, "loopStackLine("))
      << "src/main.cpp must call mm::platform::loopStackLine exactly three times: the boot's line "
         "when setup() ends, the `stack` line of `status`, and the loop task's line of "
         "`get mqtt.status`";
  EXPECT_EQ(1u, occurrences(main, "getArduinoLoopTaskStackSize()"))
      << "the loop task's size is read in one place, the seam of src/platform/LoopStack.h";
  EXPECT_EQ(1u, occurrences(main, "uxTaskGetStackHighWaterMark(loopTaskHandle)"))
      << "and so is the least that was ever free";
}

// **`status` prints it.** This is the one task 65 got wrong: the line went beside the observer's
// own `stack` lines, which are in `printMqttStatus` and not in `printStatus`, and `status` printed
// no such line at all while two documents said it did.
TEST(TheLoopStackLine, StatusPrintsTheLoopTasksLineAndNoOther) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty()) << "src/main.cpp could not be read";
  const std::string status = functionBody(main, "void printStatus(Stream& out) {");
  ASSERT_FALSE(status.empty()) << "src/main.cpp has no printStatus(Stream&)";
  EXPECT_EQ(1u, occurrences(status, "loopStackLine("))
      << "`status` prints the loop task's line, from the one function that forms it";
  EXPECT_EQ(1u, occurrences(status, "\"stack     %s\\r\\n\""))
      << "under the same `stack` prefix every other line of `status` is aligned to";
  EXPECT_EQ(std::string::npos, status.find("slot %d task"))
      << "and the observer's two tasks' lines stay in `get mqtt.status`, which is where the rest "
         "of the observer's memory is read";
}

// **`get mqtt.status` keeps all three of its lines**: the loop task's, for scale, and the
// observer's two tasks'. Nothing a person reads there today is taken away by this task.
TEST(TheLoopStackLine, GetMqttStatusKeepsItsThreeLines) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty()) << "src/main.cpp could not be read";
  const std::string mqtt = functionBody(main, "void printMqttStatus(Stream& out) {");
  ASSERT_FALSE(mqtt.empty()) << "src/main.cpp has no printMqttStatus(Stream&)";
  EXPECT_EQ(1u, occurrences(mqtt, "loopStackLine(")) << "the loop task's line, as before";
  EXPECT_EQ(2u, occurrences(mqtt, "\"stack     slot %d task:"))
      << "and a slot's line in both of its shapes: measured, and nothing measured yet";
  EXPECT_EQ(2u, occurrences(mqtt, "mm::MqttClient::kTaskStackBytes"))
      << "a slot task's size is the client's own constant, 6144 bytes, and not a number typed here";
}

// **The boot prints it when `setup()` ends**, which is the line 0.7.3 never reached.
TEST(TheLoopStackLine, TheBootPrintsItWhenSetupEnds) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty()) << "src/main.cpp could not be read";
  const std::string setup = functionBody(main, "\nvoid setup() {");
  ASSERT_FALSE(setup.empty()) << "src/main.cpp has no setup()";
  EXPECT_EQ(1u, occurrences(setup, "loopStackLine(")) << "one line, at the end of setup()";
  EXPECT_EQ(1u, occurrences(setup, "LOG_I(\"stack: %s\", stack)"))
      << "logged as `stack: loop task: ...`, which is what docs/field.md tells Thomas to look for";
}

// **And the loop task keeps its 16 384 bytes** (task p1.32-93, deliverable 6). The pile that
// gave a V3 back some thirty kilobytes was asked explicitly not to take them from here: this is
// the task the console's command, the mesh, the agent's call, the TLS handshake, a release's
// signature and the fetch of a 1.4 MB image all run on, nested, and 8 192 bytes is what 0.7.3
// did not start in. A key that moved would be the cheapest kilobytes on the board and the ones
// that restart it for ever, so it has a rail of its own.
TEST(TheLoopStackLine, TheTaskKeepsItsSixteenKilobytes) {
  const std::string sdkconfig = fileText("sdkconfig.defaults");
  ASSERT_FALSE(sdkconfig.empty());
  EXPECT_NE(sdkconfig.find("CONFIG_ARDUINO_LOOP_STACK_SIZE=16384"), std::string::npos)
      << "the loop task's stack moved; 0.7.3 is what 8 192 did";

  // And the reason is where a reader of the header will find it.
  const std::string header = fileText("src/platform/LoopStack.h");
  ASSERT_FALSE(header.empty());
  EXPECT_NE(header.find("16 384"), std::string::npos);
  EXPECT_NE(header.find("CONFIG_ARDUINO_LOOP_STACK_SIZE"), std::string::npos);

  // tools/check-sdkconfig.py carries the key, because it differs from the Arduino core's own.
  const std::string rail = fileText("tools/check-sdkconfig.py");
  ASSERT_FALSE(rail.empty());
  EXPECT_NE(rail.find("\"ARDUINO_LOOP_STACK_SIZE\": (\"8192\", \"16384\","), std::string::npos);
}

// ---- a task whose stack runs low (task p1.32-94, deliverable 7) ------------------------------

TEST(TheStackWatch, TheWarnLineIsWrittenOnceAndNotAgain) {
  mm::platform::StackWatch watch;
  char line[mm::platform::kStackLineCap] = {0};

  // Healthy, and Risskov's own figure of 16 December: 1 716 is over the kilobyte, so nothing.
  EXPECT_FALSE(watch.ranLow("slot 1 task", 6144, 2328, line, sizeof line));
  EXPECT_FALSE(watch.ranLow("slot 1 task", 6144, 1716, line, sizeof line));
  EXPECT_FALSE(watch.warned());
  EXPECT_STREQ("", line);

  // Under it: one line, and the figures a bench reads.
  ASSERT_TRUE(watch.ranLow("slot 1 task", 6144, 816, line, sizeof line));
  EXPECT_TRUE(watch.warned());
  EXPECT_STREQ("slot 1 task: 816 of 6144 bytes free at the least, under 1024", line);

  // ...and not again, however much lower it goes. A figure that only falls would otherwise write
  // this line on every pass of the loop for ever.
  line[0] = '\0';
  EXPECT_FALSE(watch.ranLow("slot 1 task", 6144, 800, line, sizeof line));
  EXPECT_FALSE(watch.ranLow("slot 1 task", 6144, 8, line, sizeof line));
  EXPECT_STREQ("", line) << "the line is written once";
  EXPECT_TRUE(watch.warned());
}

TEST(TheStackWatch, NothingMeasuredIsNotLow) {
  mm::platform::StackWatch watch;
  char line[mm::platform::kStackLineCap] = {0};
  // FreeRTOS's high-water mark is 0 before the task has run, and esp-mqtt's client reads 0 until
  // its first event: a board that warned about that would warn at every boot.
  EXPECT_FALSE(watch.ranLow("slot 2 task", 6144, 0, line, sizeof line));
  EXPECT_FALSE(watch.warned());
  EXPECT_EQ(1024u, mm::platform::kStackLowBytes);
}

// Each slot has one watch of its own, and `loop()` offers each of them the figure its client
// read - from the client's own constant, not a number typed in src/main.cpp.
TEST(TheStackWatch, TheLoopWatchesEverySlotsTaskFromTheClientsOwnFigure) {
  const std::string main = fileText("src/main.cpp");
  ASSERT_FALSE(main.empty());
  EXPECT_NE(main.find("mm::platform::StackWatch slotStack[mm::observer::kSlots];"), std::string::npos)
      << "one watch per slot, so that one slot's line does not silence the other's";
  const std::string watcher = functionBody(main, "void watchSlotStacks() {");
  ASSERT_FALSE(watcher.empty()) << "src/main.cpp has no watchSlotStacks()";
  EXPECT_NE(watcher.find("mm::MqttClient::kTaskStackBytes"), std::string::npos)
      << "the task's size is the client's own constant";
  EXPECT_NE(watcher.find("clients[s]->stackLowWater()"), std::string::npos)
      << "and the figure is the one the client read on the task itself";
  EXPECT_NE(watcher.find("mm::logf(mm::LogLevel::Warn, \"stack: %s\", line)"), std::string::npos)
      << "warned under the same `stack:` prefix the boot line uses";
  const std::string loop = functionBody(main, "\nvoid loop() {");
  ASSERT_FALSE(loop.empty());
  EXPECT_EQ(1u, occurrences(loop, "watchSlotStacks();")) << "offered a figure once a pass, and nowhere else";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
