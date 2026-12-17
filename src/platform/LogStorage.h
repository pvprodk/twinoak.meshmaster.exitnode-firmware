// Where this board's log ring lives (task p1.31-89).
//
// `mm::LogRing` is handed its storage (agent/LogRing.h) and has four kilobytes of its own, which
// is what every board had before this task and what a board without PSRAM still uses. A board
// **with** PSRAM - a Heltec V4, a ThinkNode M7 (src/observer/Board.h, `BoardProfile::psram`) - is
// given sixty-four kilobytes of that instead, once, at start: a follow of ten minutes at
// `log.level debug` with `log.frames on` is thousands of lines, and 4 kB of them is about twelve
// seconds. The internal heap is not touched either way - the four kilobytes are static RAM and the
// sixty-four are PSRAM's - which is the whole reason for the split: a V3 has no PSRAM and no heap
// to spare, and a board with 2 or 8 MB of it can hold a quarter of an hour of a busy log.
//
// **The allocation is a seam**, so that a host test can hand in storage that is not PSRAM's and a
// board can hand in `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)` - this file names neither the
// ESP-IDF nor Arduino and is in `[env:native]`'s own build. A seam that answers nullptr leaves the
// ring on its four static kilobytes with one warn line, because a board that cannot have the
// larger ring is still a board whose log `dump` prints.

#pragma once

#include <stddef.h>

#include <agent/LogRing.h>

#include "observer/Board.h"

namespace mm {
namespace platform {

// What a board with PSRAM gives the ring: sixty-four kilobytes, which at the fifty-odd bytes a
// log line comes to is something over a thousand lines - about ten minutes of a board at `debug`
// with the frames on, which is as long as a follow is likely to be read for.
constexpr size_t kPsramLogRingBytes = 64u * 1024u;

// Give the one log ring the storage this board has. `alloc` is asked for `kPsramLogRingBytes`
// **only on a board whose profile says it has PSRAM**, and must answer memory that is not the
// internal heap's (a board) or a test's own buffer; nullptr from it, or a board without PSRAM,
// leaves the ring on its own four kilobytes. Returns the capacity the ring ended with.
//
// Called once, at start, before much has been logged - and what has been logged is carried over
// all the same (`LogRing::attach`).
size_t attachLogRing(LogRing& ring, const observer::BoardProfile& board, void* (*alloc)(size_t bytes));

}  // namespace platform
}  // namespace mm
