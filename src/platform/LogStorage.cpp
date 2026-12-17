#include "LogStorage.h"

#include <agent/Log.h>

namespace mm {
namespace platform {

size_t attachLogRing(LogRing& ring, const observer::BoardProfile& board, void* (*alloc)(size_t bytes)) {
  if (!board.psram || alloc == nullptr) return ring.capacity();  // a V3: the four static kilobytes
  void* const block = alloc(kPsramLogRingBytes);
  if (block == nullptr || !ring.attach(static_cast<char*>(block), kPsramLogRingBytes)) {
    // The one warn line the task asks for: the board is as it was before this task, with a log
    // ring of four kilobytes, and `dump` and a follow both still work on it.
    LOG_W("log: %u bytes of PSRAM could not be had for the log; it keeps its %u static bytes",
          static_cast<unsigned>(kPsramLogRingBytes), static_cast<unsigned>(ring.capacity()));
    return ring.capacity();
  }
  LOG_I("log: the ring is %u bytes in PSRAM", static_cast<unsigned>(ring.capacity()));
  return ring.capacity();
}

}  // namespace platform
}  // namespace mm
