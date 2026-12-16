#include "Handshakes.h"

#include <cstdio>

namespace mm {
namespace platform {

namespace {

// Wrap-safe "now is at or past `at`", as src/observer/Connection.cpp's own.
bool reached(uint32_t now, uint32_t at) { return static_cast<int32_t>(now - at) >= 0; }

}  // namespace

uint32_t HandshakeTurn::awaitSlot() {
  // Not this board's rule, no seams, or nobody holding the turn: nothing to wait for. The
  // ordinary call takes this line and costs one comparison.
  if (!oneAtATime_ || millis_ == nullptr || rest_ == nullptr) return 0;
  if (slot_ < 0) return 0;
  const uint32_t began = millis_();
  const uint32_t giveUpAt = began + kHandshakeWaitMs;
  while (slot_ >= 0) {
    if (reached(millis_(), giveUpAt)) {
      stats_.uplinkWentAnyway++;
      break;
    }
    rest_(kHandshakeLookMs);
  }
  const uint32_t waited = millis_() - began;
  stats_.uplinkWaits++;
  stats_.uplinkWaitedMs += waited;
  if (waited > stats_.longestWaitMs) stats_.longestWaitMs = waited;
  return waited;
}

bool HandshakeTurn::slotMayOpen(char* why, size_t cap) {
  if (!oneAtATime_ || !inCall_) return true;
  if (why != nullptr && cap > 0) std::snprintf(why, cap, "waiting for the uplink's call to end");
  stats_.slotsHeldBack++;
  return false;
}

void HandshakeTurn::slotBegan(int slot) {
  if (!oneAtATime_) return;
  slot_ = slot;
}

void HandshakeTurn::slotEnded(int slot) {
  if (slot_ == slot) slot_ = -1;
}

void HandshakeTurn::describe(char* out, size_t cap) const {
  if (out == nullptr || cap == 0) return;
  if (!oneAtATime_) {
    std::snprintf(out, cap, "not on this board: its TLS buffers are in psram, so two handshakes do not meet");
    return;
  }
  char who[56];
  if (slot_ >= 0) {
    std::snprintf(who, sizeof who, "slot %d is in its handshake", slot_ + 1);
  } else if (inCall_) {
    std::snprintf(who, sizeof who, "a call of the uplink is in flight");
  } else {
    std::snprintf(who, sizeof who, "nobody is in a handshake");
  }
  if (stats_.uplinkWaits == 0) {
    std::snprintf(out, cap, "one at a time: %s; no call has waited, %lu slot(s) held back", who,
                  static_cast<unsigned long>(stats_.slotsHeldBack));
    return;
  }
  std::snprintf(out, cap,
                "one at a time: %s; %lu call(s) waited, the longest %lu ms, %lu went anyway, %lu slot(s) held back", who,
                static_cast<unsigned long>(stats_.uplinkWaits), static_cast<unsigned long>(stats_.longestWaitMs),
                static_cast<unsigned long>(stats_.uplinkWentAnyway), static_cast<unsigned long>(stats_.slotsHeldBack));
}

}  // namespace platform
}  // namespace mm
