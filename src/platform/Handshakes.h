// One TLS handshake at a time on a board that has room for one (task p1.32-94).
//
// A handshake is the expensive moment of this firmware's life with memory. The walk of
// 2 November measured the MeshMaster uplink's at 26 404 bytes of internal heap on a Heltec V3
// against a slot's steady 19 468, and 16 December's Risskov - the same board on 0.7.13 - had
// 38 172 bytes free half a minute after a power-on and 10 828 as its least ever. Two handshakes
// that meet in that heap are what no gate built on what a slot costs *at rest* can see coming,
// and on 16 December Risskov lost one slot to the heap guard and then both to transport errors.
//
// There are two handshakers and they run on different tasks: a broker slot's, on esp-mqtt's own
// task (src/net/MqttClient.h, kTaskStackBytes), and the uplink's, on the loop task
// (src/agent/KeepAlive.h, whenever a call has no kept connection to reuse). Nothing made them
// take turns, because neither knew of the other. This is the thing that knows:
//
//   a slot asks   before it calls its client's open(), through `slotMayOpen()`. It is told no
//                 while a call of the uplink is in flight, and waits as it waits for heap.
//   a slot holds  from open() to the event that ends the handshake - taken and released by the
//                 **client** (src/net/MqttClient.cpp), because the handshake ends on the
//                 client's own task and the loop task only hears about it a pass later. A turn
//                 released by the state machine would be released too late to be worth taking.
//   the uplink    marks its call and then waits for a slot's handshake to end before it begins:
//                 `kHandshakeWaitMs` at most, and then it goes anyway. **Every call waits**
//                 (task p1.31-95), not only one that has to open a connection: a call over the
//                 kept connection makes no handshake of its own but still takes 6 000 to 9 000
//                 bytes while it runs, and one of those *inside* a slot's handshake is where
//                 Risskov's 2 740 free bytes came from on 16 December.
//                 **The uplink is never the one to lose** (README's rails: the radio first, then
//                 the MeshMaster uplink, then the observer), so the wait is bounded and the call
//                 is made whatever the answer.
//
// **A board with PSRAM takes no turns.** There the large mbedtls allocations go to PSRAM
// (src/platform/TlsHeap.h) and two handshakes never meet in the internal heap, so `begin()` is
// told so and every call below becomes a no-op: nothing on a Heltec V4 or a ThinkNode M7 waits
// for anything it did not wait for before. The one place the board is asked is src/main.cpp.
//
// Host-portable and host-tested (test/test_connection): the clock and the short rest are seams,
// and a turn that was never begun lets everything through at once - which is what every consumer
// that sets none gets, this firmware's own host tests included.
//
// Two members cross tasks - whether a call is in flight, and which slot holds the turn - and
// both are `volatile` with plain assignment, the same bargain src/platform/TlsHeap.cpp strikes
// with its watch: a release seen a few milliseconds late is at worst a wait that long, never a
// wrong answer, and each is written on one task (`callBegan`/`callEnded` and `slotBegan` on the
// loop task, `slotEnded` on the client's task at the event or on the loop task at close()).

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mm {
namespace platform {

// How long an uplink call waits for a slot's handshake to end before it goes anyway (every call,
// since task p1.31-95). Fifteen seconds is the task's figure and it is an upper
// bound, not a delay: a slot's handshake against a broker takes a second or two, and the
// observer's own kConnectTimeoutMs gives up on one at sixty. What the fifteen buy is the
// ordinary case - a slot a second from `connected` - without ever letting a slot that is stuck
// hold up the uplink's heartbeat, which is the call that keeps an exit node on the air.
constexpr uint32_t kHandshakeWaitMs = 15000;

// How long the wait rests between looks. Short enough that an ordinary handshake is not rounded
// up by much, long enough that fifteen seconds is not fifteen hundred looks.
constexpr uint32_t kHandshakeLookMs = 20;

// The longest line `describe()` writes.
constexpr size_t kHandshakeLineCap = 200;

class HandshakeTurn {
 public:
  // Whether this board takes turns at all, its monotonic clock, and a short rest on the calling
  // task (the Arduino core's `delay`, a test's clock-mover). `oneAtATime` false - a board whose
  // TLS buffers are in PSRAM - makes every call below a no-op, and so does a turn that was never
  // begun at all.
  void begin(bool oneAtATime, uint32_t (*millisNow)(), void (*rest)(uint32_t ms)) {
    oneAtATime_ = oneAtATime;
    millis_ = millisNow;
    rest_ = rest;
  }
  bool oneAtATime() const { return oneAtATime_; }

  // ---- the uplink (src/agent/KeepAlive.cpp), on the loop task ------------------------------

  // A call is in flight from here until `callEnded()`. Nothing waits for this; what it does is
  // keep a slot from beginning a handshake underneath a call that is already running.
  void callBegan() { inCall_ = oneAtATime_; }
  void callEnded() { inCall_ = false; }
  bool callInFlight() const { return inCall_; }

  // Wait for a slot's handshake to end before this call goes: `kHandshakeWaitMs` at most, and
  // then go whatever the answer. **Every call of the uplink waits here** (task p1.31-95) - the
  // ones that open a connection and the ones that reuse what is kept, because both of them take
  // heap and a slot's handshake has none to spare. Returns how long it waited - 0 when no slot
  // held the turn, which is the ordinary case and costs one comparison.
  uint32_t awaitSlot();

  // ---- a broker slot, on the loop task and on its client's ---------------------------------

  // Whether a slot may call its client's open() now. False while a call of the uplink is in
  // flight; `why` (cap bytes) is then the phrase the slot shows as its reason. The *other
  // slot's* handshake is the state machine's own rule and not this one's: it can read the other
  // slot's state and does (src/observer/Connection.cpp, tryToOpen).
  bool slotMayOpen(char* why, size_t cap);

  // Slot `slot` (0-based) has begun its handshake, and has ended it. `slotEnded` is idempotent
  // and ignores a slot that does not hold the turn, so a client may call it from its event and
  // from its close() both.
  void slotBegan(int slot);
  void slotEnded(int slot);
  // Which slot holds the turn, or -1.
  int slotHandshaking() const { return slot_; }

  struct Stats {
    uint32_t uplinkWaits = 0;       // calls that found a slot in its handshake and waited
    uint32_t uplinkWaitedMs = 0;    // how long they waited in all
    uint32_t longestWaitMs = 0;     // the longest one of them
    uint32_t uplinkWentAnyway = 0;  // calls that waited the whole bound and made their handshake
    uint32_t slotsHeldBack = 0;     // times a slot was told to wait for a call in flight
  };
  const Stats& stats() const { return stats_; }

  // One line for `get mqtt.status`, into `out` (NUL-terminated, never empty):
  //
  //   one at a time: nobody is in a handshake; no call has waited, 0 slot(s) held back
  //   one at a time: slot 1 is in its handshake; 3 call(s) waited, the longest 1240 ms, 0 went anyway, 1 slot(s) held back
  //   not on this board: its TLS buffers are in psram, so two handshakes do not meet
  void describe(char* out, size_t cap) const;

 private:
  bool oneAtATime_ = false;
  uint32_t (*millis_)() = nullptr;
  void (*rest_)(uint32_t ms) = nullptr;
  volatile bool inCall_ = false;
  volatile int slot_ = -1;
  Stats stats_;
};

}  // namespace platform
}  // namespace mm
