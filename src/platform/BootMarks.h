// What the heap had at each mark of the start, and the one `boot` line of `status` that says so
// (task p1.32-92).
//
// A map says what the image's static RAM is. Nothing says what the *heap* is, and the heap is what
// a broker slot opens out of: on 16 December Risskov - a Heltec V3 - had 38 172 bytes free half a
// minute after a power-on where `docs/observer.md` has the same board at 120 392 on 2 November,
// and its `min ever` was 10 828, under the 16 384 the gate exists to keep. The start alone had
// taken it there, and no figure of the start existed to say which part of the start did it.
//
// So the board says. Free heap and the largest free block are read at six fixed marks, in the
// order a board passes them:
//
//   settings   the settings store is open, before anything else has allocated
//   mesh       the radio and MeshCore have begun (or the radio failed and they have not)
//   wifi       the link has been started
//   uplink     the uplink's first TLS handshake to meshmaster.dk is done
//   slot 1     the first broker slot's first connect is done
//   slot 2     the second's
//
// The two figures come from a seam - `ESP.getFreeHeap()` and `ESP.getMaxAllocHeap()` on a board
// (src/main.cpp), a test's own figures on a host - so the line a person reads at the window is the
// line a test holds, exactly as src/platform/LoopStack.h's is. A mark is taken once: the first
// reading is the one that matters, and a slot that reconnects later does not overwrite it.
//
// Portable and host-tested (test/test_boot_marks). Nothing here is a secret and nothing here is
// overheard: byte counts of this board's own RAM.

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mm {
namespace platform {

// The marks, in the order a board passes them. The order is the order they are printed in.
enum class BootMark : uint8_t {
  SettingsOpen = 0,
  MeshBegun = 1,
  WifiStarted = 2,
  UplinkHandshook = 3,
  Slot1Connected = 4,
  Slot2Connected = 5,
};

// How many there are. A mark added here is a word added to the line.
constexpr int kBootMarks = 6;

// What the seam answers with: the free internal heap and the largest block that could be
// allocated out of it, both in bytes.
struct HeapReading {
  uint32_t freeBytes = 0;
  uint32_t largestBlock = 0;
};

// One mark, once it has been taken.
struct HeapAt {
  bool taken = false;
  uint32_t freeBytes = 0;
  uint32_t largestBlock = 0;
};

// Where the two numbers come from. The board sets its own in `setup()`, before the first mark; a
// test sets its own. With no reader no mark is ever taken, which is a host's default and on a
// board cannot happen after `setup()` has begun.
typedef HeapReading (*HeapReader)();
void readBootHeapWith(HeapReader reader);

// Take `mark` now, if it has not been taken and a reader is set. Cheap enough to call from
// `loop()`: two reads of the heap and a store, and nothing at all once the mark is taken.
void markBoot(BootMark mark);

// What a mark holds. `taken` false is a mark the board has not reached.
const HeapAt& bootMark(BootMark mark);

// Tests only: forget every mark and the reader with them.
void forgetBootMarks();

// The one line `status` prints, into `out` (NUL-terminated, never empty):
//
//   free/largest block: settings 310284/204788, mesh 198432/110592, wifi 142000/90000, uplink
//   120392/102388, slot 1 100924/86004, slot 2 not yet
//
//   nothing measured yet
//
// The caller puts it behind its own prefix - `boot      ` in `status`.
void bootLine(char* out, size_t cap);

}  // namespace platform
}  // namespace mm
