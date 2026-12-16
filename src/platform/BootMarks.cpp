#include "BootMarks.h"

#include <stdio.h>

namespace mm {
namespace platform {

namespace {

HeapReader theReader = nullptr;
HeapAt theMarks[kBootMarks];
const HeapAt kNothing;

// The word each mark is printed under. One per BootMark, in its order.
const char* const kNames[kBootMarks] = {"settings", "mesh", "wifi", "uplink", "slot 1", "slot 2"};

int indexOf(BootMark mark) {
  const int at = static_cast<int>(mark);
  return at >= 0 && at < kBootMarks ? at : -1;
}

}  // namespace

void readBootHeapWith(HeapReader reader) { theReader = reader; }

void markBoot(BootMark mark) {
  const int at = indexOf(mark);
  if (at < 0 || theReader == nullptr || theMarks[at].taken) return;
  const HeapReading now = theReader();
  theMarks[at].taken = true;
  theMarks[at].freeBytes = now.freeBytes;
  theMarks[at].largestBlock = now.largestBlock;
}

const HeapAt& bootMark(BootMark mark) {
  const int at = indexOf(mark);
  return at < 0 ? kNothing : theMarks[at];
}

void forgetBootMarks() {
  theReader = nullptr;
  for (int i = 0; i < kBootMarks; i++) theMarks[i] = HeapAt();
}

void bootLine(char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  out[0] = '\0';
  bool any = false;
  for (int i = 0; i < kBootMarks; i++) {
    if (theMarks[i].taken) any = true;
  }
  if (!any) {
    snprintf(out, cap, "nothing measured yet");
    return;
  }
  size_t at = 0;
  const int wrote = snprintf(out, cap, "free/largest block:");
  if (wrote < 0) return;
  at = static_cast<size_t>(wrote) < cap ? static_cast<size_t>(wrote) : cap - 1;
  for (int i = 0; i < kBootMarks && at + 1 < cap; i++) {
    int more;
    if (theMarks[i].taken) {
      more = snprintf(out + at, cap - at, "%s %s %lu/%lu", i == 0 ? "" : ",", kNames[i],
                      static_cast<unsigned long>(theMarks[i].freeBytes),
                      static_cast<unsigned long>(theMarks[i].largestBlock));
    } else {
      more = snprintf(out + at, cap - at, "%s %s not yet", i == 0 ? "" : ",", kNames[i]);
    }
    if (more < 0) return;
    at += static_cast<size_t>(more) < cap - at ? static_cast<size_t>(more) : cap - at - 1;
  }
}

}  // namespace platform
}  // namespace mm
