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
//
// **And the call waits its turn here, whatever kind of call it is** (task p1.31-95). Task 94 made
// only a call that had to *open* a connection wait, because only such a call makes a handshake of
// its own - but a call over the kept connection still takes 6 000 to 9 000 bytes of internal heap
// while it runs, and Risskov's log of 16 December has one of those inside a slot's handshake, on
// the reconnect that took the board's heap to 2 740 bytes. So the wait is **one rule in one
// place**: the top of every call, where the mark is made. The two waits task 94 put at the two
// places a connection is opened are folded into this one; every return below is unchanged.
//
// The order of the two lines matters and is the only thing in this file that does: the mark goes
// up *before* the wait, so that nothing of a slot's begins a handshake while this call is waiting
// for one. It cannot deadlock - a slot that already holds the turn releases it on its own task at
// the event that ends its handshake (src/net/MqttClient.cpp), not on the task that is waiting -
// and it cannot wait for ever: `awaitSlot()` is bounded at `kHandshakeWaitMs` and then goes
// anyway, because the uplink is never the one to lose.
struct CallInFlight {
  platform::HandshakeTurn* turn;
  explicit CallInFlight(platform::HandshakeTurn* t) : turn(t) {
    if (turn != nullptr) {
      turn->callBegan();  // first: no slot begins a handshake while this call waits for one
      turn->awaitSlot();  // kHandshakeWaitMs at most, and then this call goes whatever the answer
    }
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
    // A handshake of this call's own. The turn it needs was waited for at the top of the call,
    // where **every** call of the uplink waits for one (task p1.31-95, CallInFlight above), so
    // there is nothing to wait for here.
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
    // ...and this second handshake waits for nothing either: no slot can have begun one since the
    // top of this call, because the call has been marked in flight through all of it (p1.31-95).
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
