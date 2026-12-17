// The log followed from MeshMaster: the new lines of this board's log, posted after a heartbeat
// while a person is watching them, and at no other time (task p1.31-89).
//
// Thomas, 16 December, for the owner of exit node 11, who had set `log.level debug` and
// `log.frames on` from MeshMaster and asked where to see the log: *"He requested that these where
// visible inside meshmaster, possible?"* The contract is meshmaster.dk's
// `docs/dev/exit-node-console.md` (its task p4.63-293); the two fields on the wire are
// `agent/Envelopes.h`'s `HeartbeatConsole::log` and `agent/ConfigReply.h`'s `ConsoleReply::follow`,
// the post is `mm::ConsoleLog`, and the seam is `agent/AgentLoop.h`'s `ILogFollower`.
//
// **It is not a stream.** A board nobody follows posts nothing: the server says `follow` in every
// reply while a person is watching, the board sends what is new after each heartbeat, and the
// first reply that does not say it ends the follow - the posts stop and where it had got to is
// forgotten. A restart begins again from nothing, with a new `run`.
//
// **What is sent comes out of the ring and from nowhere else** (`agent/LogRing.h`): the same bytes
// the port printed, whole lines, oldest first. Nothing is edited, nothing is redacted here and
// nothing is read for what it says - a line that could carry a secret would already have carried
// it to the terminal, and a password is stars in the line the log formats
// (`agent/Credentials.h`), before any sink. This file knows nothing of the mesh, of the settings
// store or of the credentials, and `test/test_log_follow` greps it for exactly that.
//
// **Where it counts from.** A follow starts at the oldest line the ring still holds. The cursor is
// a **line number** - `agent/LogRing.h` numbers them from 1 since the board started - and it moves
// only on a post the server took. What the ring overwrote past the cursor before it could be sent
// is `lost`, counted since the last post that was taken or since the follow began, and a 400 adds
// the lines it would not store to it.
//
// **Not a byte of RAM of its own, and this is why.** The body is written into
// `mm::AgentClient::callScratch()` - the one 7 168-byte buffer a call of the uplink works in since
// task p1.32-93 - and so is the snapshot of lines it is written from: the lines go in the tail of
// that buffer (`kLogTextCap` bytes of it) and the JSON in the head, which is bounded to the rest
// and can therefore never reach them. Both live for the length of one post, which is built and
// made inside one pass of `AgentLoop::loop()` with no call of the uplink that reads a reply into
// that buffer in flight - exactly as the settings report's body and the console ask's capture have
// been written there since task p1.32-93 and task p1.31-88. **The lines are copied** rather than
// pointed at in the ring, because the call itself logs: a body pointing into the ring would be
// rewritten under the request that was sending it.
//
// **It writes two log lines and no more** (deliverable 5): one warn when a follow has begun to
// fail, one info when it is getting through again. Not one per post, at any level, and the
// heartbeat's own debug line is not written twice for it - otherwise a board at `debug` would
// follow its own following, and the ring would fill with lines about sending the ring.
//
// Host-portable, and held by test/test_log_follow: the ring, the clock and the scratch are the
// seams, and the board's half is `src/main.cpp` and `src/platform/LogStorage.h`.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <agent/AgentLoop.h>
#include <agent/ConfigReply.h>
#include <agent/Envelopes.h>
#include <agent/LogRing.h>

namespace mm {
namespace console {

// **How much log text one post of this board carries.** The contract's ceiling is 8 192 bytes
// (`mm::kMaxConsoleLogTextLen`) and *a board may send less*; this board sends at most this much,
// which with the contract's four posts after one heartbeat is 8 192 bytes between two heartbeats -
// twice what a Heltec V3's whole ring holds, so on a V3 the ring and not the post is what decides
// whether a line is lost. The body it makes is about 2 100 bytes, which is smaller than the
// console result's 5 120 that task p1.31-88 already posts on the same kept connection, so no call
// this file makes is the largest call this firmware makes (the report's deliverable 8).
constexpr size_t kLogTextCap = 2048;

// What the body needs beside the text: `at`, `run`, `first`, `lost` and the escaping of a line
// ending, which is the one escape a log line has - two bytes become four. A scratch smaller than
// the text plus this is one this object will not follow a log with.
constexpr size_t kLogBodyRoom = 512;

class Followed final : public ILogFollower {
 public:
  struct Seams {
    // The one ring this firmware logs into (`mm::logRing()`), or a test's own.
    const LogRing* ring = nullptr;
    // UNIX seconds, or 0 while the board has no time: the post's `at`.
    uint32_t (*epoch)() = nullptr;
    // Where one post is written, for the length of that post and no longer: on a board the one
    // buffer a call of the uplink works in, which no call holds while this runs. At least
    // `kLogTextCap + kLogBodyRoom` bytes.
    char* scratch = nullptr;
    size_t scratchCap = 0;
  };

  // `run` is the number this board picked when it started, through the platform's own seam
  // (`IPlatform::random()` on a board, a test's own number on the host): the same in every post
  // until the board restarts, which is how a page tells a restart from a gap.
  void begin(const Seams& seams, uint32_t run);

  // ---- ILogFollower ----
  bool canFollowLog() override;
  void onFollowLog(bool following) override;
  bool logToPost(const char*& body, size_t& len) override;
  void onLogPosted(bool taken, bool notFollowing, bool refused) override;

  // What `status` and the tests read. Nothing of the wire depends on any of them.
  bool following() const { return following_; }
  uint32_t run() const { return run_; }
  uint32_t cursor() const { return cursor_; }    // the next line to send, or 0 while nobody follows
  uint32_t lost() const { return lost_; }        // since the last post that was taken
  uint32_t linesSent() const { return linesSent_; }  // lines the server has taken, this run

 private:
  // The follow is over: nothing is posted and where it had got to is forgotten.
  void stop();
  // Where the body goes in the scratch, and how much of it there is.
  size_t bodyCap() const { return seams_.scratchCap - kLogTextCap; }
  char* textBuffer() const { return seams_.scratch + bodyCap(); }

  Seams seams_;
  bool begun_ = false;
  uint32_t run_ = 0;

  bool following_ = false;
  bool failing_ = false;     // the one warn line has been written and no info line since
  uint32_t cursor_ = 0;      // the next line to send, 1-based; 0 while nobody follows
  uint32_t lost_ = 0;
  uint32_t linesSent_ = 0;

  bool inFlight_ = false;    // a body was handed over and its answer has not come back
  uint32_t sentFirst_ = 0;   // what that body carries: the first line and how many
  uint32_t sentLines_ = 0;
};

}  // namespace console
}  // namespace mm
