// The loop task's stack: how big it is, and the least of it that was ever free (task p1.17-65).
//
// Everything this firmware does in `setup()` and `loop()` runs on one FreeRTOS task - the Arduino
// core's `loopTask` - and that includes the TLS handshake, a release's signature and the fetch of
// a 1.4 MB image. 0.7.3 did not start because three copies of an update's record did not fit the
// 8 192 bytes that task had; it has 16 384 since (`CONFIG_ARDUINO_LOOP_STACK_SIZE`,
// sdkconfig.defaults), and nobody had ever measured what is left of them. So the board says:
//
//   * one line of the boot log, when `setup()` ends;
//   * the `stack` line of `status`;
//   * the first `stack` line of `get mqtt.status`, above the observer's two tasks' own.
//
// **All three are this one function's words.** The two numbers come from a seam - the
// configuration and FreeRTOS's own high-water mark on a board (src/main.cpp), a test's own
// figures on a host - so that the line a person reads at the window is the line a test holds.
//
// **And any other task's, when it runs low** (task p1.32-94). Slot 1 of Risskov, a minute after
// a start on 16 December, had 1 716 bytes of its 6 144 free at the least, and nothing said so:
// the figure was there to be read in `get mqtt.status` and nowhere else, so a person had to go
// and look. `StackWatch` below is the one warn line a task gets when its least-ever-free falls
// under kStackLowBytes - once, and not again, because a figure that only falls would otherwise
// write that line every pass of the loop for ever.
//
// Portable and host-tested (test/test_loop_stack). Nothing here is a secret and nothing here is
// overheard: two byte counts of this board's own RAM.

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mm {
namespace platform {

// The loop task's stack. `sizeBytes` 0 is *nothing to say*: no seam has been set, which on a
// board cannot happen after `setup()` has begun and on a host is the default.
struct LoopStack {
  uint32_t sizeBytes = 0;
  // The smallest number of bytes that was ever free on the task, as FreeRTOS has watched it
  // since the task began. 0 before anything was measured.
  uint32_t leastEverFree = 0;
};

// Where the two numbers come from. The board sets its own in `setup()`; a test sets its own.
typedef LoopStack (*LoopStackReader)();
void readLoopStackWith(LoopStackReader reader);

// The one line the boot log and `status` both print, into `out` (NUL-terminated, never empty):
//
//   loop task: 16384 bytes, the least ever free 11240
//   loop task: 16384 bytes; nothing measured yet
//   loop task: nothing measured yet
//
// The caller puts it behind its own prefix - `stack: ` in the log, `stack     ` in `status`.
void loopStackLine(char* out, size_t cap);

// ---- a task whose stack runs low (task p1.32-94) ---------------------------------------------

// Under this many bytes ever free, a task's stack is worth one line at the port. A kilobyte: the
// deepest call a slot's task makes is mbedtls's parse and verification of the broker's
// certificate chain, about 3 KB at this version, and a thousand bytes behind that is the margin
// between a stack that holds and a board that restarts without a word.
constexpr uint32_t kStackLowBytes = 1024;

// The longest line `StackWatch::ranLow` writes.
constexpr size_t kStackLineCap = 96;

// One task's watch: the caller keeps one per task and offers it every reading it has.
class StackWatch {
 public:
  // A reading of `leastEverFree` bytes ever free on a task of `sizeBytes` called `who`. True
  // **exactly once** - the first reading under kStackLowBytes - and `out` (cap, kStackLineCap is
  // enough) then holds the line to warn with:
  //
  //   slot 1 task: 816 of 6144 bytes free at the least, under 1024
  //
  // A reading of 0 is *nothing measured yet* and is never low: FreeRTOS's high-water mark is 0
  // before a task has run, and a board that warned about that would warn at every boot.
  bool ranLow(const char* who, uint32_t sizeBytes, uint32_t leastEverFree, char* out, size_t cap);
  bool warned() const { return warned_; }

 private:
  bool warned_ = false;
};

}  // namespace platform
}  // namespace mm
