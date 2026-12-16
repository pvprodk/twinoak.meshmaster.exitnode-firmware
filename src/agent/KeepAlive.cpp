#include "KeepAlive.h"

namespace mm {
namespace uplink {

const char* KeepAlive::whyText(Why w) {
  switch (w) {
    case Why::NotYet:
      return "the first call";
    case Why::ServerClosed:
      return "the server closed it";
    case Why::CallFailed:
      return "the last call failed";
    case Why::RootChanged:
      return "the root changed";
    case Why::Dropped:
      return "dropped on purpose";
    case Why::NotKept:
      return "the server answered and closed";
  }
  return "";
}

namespace {

// A call is in flight from the top of `call()` to every one of its returns (task p1.32-94): a
// slot does not begin a handshake underneath one. A guard rather than a line at each return,
// because a return added later would otherwise leave the mark standing for ever.
struct CallInFlight {
  platform::HandshakeTurn* turn;
  explicit CallInFlight(platform::HandshakeTurn* t) : turn(t) {
    if (turn != nullptr) turn->callBegan();
  }
  ~CallInFlight() {
    if (turn != nullptr) turn->callEnded();
  }
  CallInFlight(const CallInFlight&) = delete;
  CallInFlight& operator=(const CallInFlight&) = delete;
};

}  // namespace

Attempt KeepAlive::call(Transport& t, Root root, uint32_t nowEpoch) {
  const CallInFlight inFlight(turn_);
  counters_.calls++;
  lastHandshook_ = false;
  lastReopened_ = false;

  // Reuse only what the client still sees alive, and only against the same root. A kept
  // connection the client no longer sees is the server's idle timeout at work (or the link's),
  // and is not a failure of anything: the call goes on a new one.
  bool reuse = kept_ && t.connected();
  if (kept_ && !reuse) {
    kept_ = false;
    why_ = Why::ServerClosed;
  }
  if (reuse && keptRoot_ != root) {
    kept_ = false;
    reuse = false;
    why_ = Why::RootChanged;
  }
  if (!reuse) {
    t.close();  // nothing kept, or not the right thing: start from a client with no history
    // A handshake, and on a board without PSRAM a turn to wait for: a broker slot that is in
    // its own handshake has it, and this waits kHandshakeWaitMs for it at most (task p1.32-94).
    if (turn_ != nullptr) turn_->awaitSlot();
    counters_.handshakes++;
    lastHandshook_ = true;
  }

  Attempt a = t.exchange(root);

  if (reuse && a.code <= 0 && a.tlsError == 0) {
    // The kept connection was dead under the request - a router that dropped the idle session,
    // a close that arrived after the probe. Once, inside this call: a new connection, the same
    // request. What comes back from that is the call's answer, failure included.
    counters_.reopened++;
    lastReopened_ = true;
    t.close();
    if (turn_ != nullptr) turn_->awaitSlot();
    counters_.handshakes++;
    lastHandshook_ = true;
    a = t.exchange(root);
  } else if (reuse) {
    counters_.reused++;
  }

  if (a.code <= 0) {
    // A failed call keeps nothing: the client has stopped, and the next call starts clean.
    t.close();
    kept_ = false;
    why_ = Why::CallFailed;
    return a;
  }
  const bool stillThere = t.connected();
  if (stillThere) {
    if (!kept_ || lastHandshook_) keptSince_ = nowEpoch;
    kept_ = true;
    keptRoot_ = root;
  } else {
    t.close();
    kept_ = false;
    why_ = Why::NotKept;
  }
  return a;
}

bool KeepAlive::linkRemade(Transport& t, uint32_t connects) {
  if (!linkSeen_) {
    linkSeen_ = true;
    linkConnects_ = connects;
    return false;
  }
  if (connects == linkConnects_) return false;
  linkConnects_ = connects;
  const bool wasKept = kept_;
  drop(t);
  return wasKept;
}

void KeepAlive::drop(Transport& t) {
  t.close();
  if (kept_) why_ = Why::Dropped;
  kept_ = false;
}

}  // namespace uplink
}  // namespace mm
