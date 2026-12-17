#include "Followed.h"

#include <agent/Log.h>

namespace mm {
namespace console {

void Followed::begin(const Seams& seams, uint32_t run) {
  seams_ = seams;
  run_ = run;
  begun_ = seams.ring != nullptr && seams.scratch != nullptr && seams.scratchCap >= kLogTextCap + kLogBodyRoom;
  following_ = false;
  failing_ = false;
  cursor_ = 0;
  lost_ = 0;
  linesSent_ = 0;
  inFlight_ = false;
  if (!begun_) {
    LOG_W("console: no seams for the log; this board's log is its cable's");
  }
}

bool Followed::canFollowLog() { return begun_; }

void Followed::onFollowLog(bool following) {
  if (!begun_ || following == following_) return;
  if (!following) {
    // The first reply that does not say it: the posts stop and where it had got to is forgotten,
    // so a later follow starts at the oldest line the ring holds by then.
    stop();
    return;
  }
  following_ = true;
  failing_ = false;
  lost_ = 0;
  linesSent_ = 0;
  inFlight_ = false;
  // **Following starts at the oldest line the ring holds** (the contract). A ring with nothing
  // whole in it starts at the next line to be written, so that nothing is counted lost for lines
  // that were never there.
  const uint32_t oldest = seams_.ring->firstHeldLine();
  cursor_ = oldest > 0 ? oldest : seams_.ring->lines() + 1;
}

bool Followed::logToPost(const char*& body, size_t& len) {
  if (!begun_ || !following_) return false;
  char* const text = textBuffer();
  size_t cap = kLogTextCap;
  for (;;) {
    uint32_t firstLine = 0;
    uint32_t lines = 0;
    const size_t textLen = seams_.ring->copyLinesFrom(cursor_, text, cap, firstLine, lines);
    // What the ring overwrote past the cursor before it could be sent: counted the moment it is
    // noticed, whether anything goes out now or not, so that the next post that does go names it.
    if (firstLine > cursor_) {
      lost_ += firstLine - cursor_;
      cursor_ = firstLine;
    }
    if (lines == 0 || textLen == 0) return false;  // nothing whole to send

    ConsoleLog post;
    post.at = seams_.epoch != nullptr ? seams_.epoch() : 0;
    post.run = run_;
    post.first = firstLine;
    post.lost = lost_;
    post.text = text;
    post.textLen = textLen;
    const size_t written = writeConsoleLog(post, seams_.scratch, bodyCap());
    if (written > 0) {
      body = seams_.scratch;
      len = written;
      sentFirst_ = firstLine;
      sentLines_ = lines;
      inFlight_ = true;
      return true;
    }
    if (lines == 1) {
      // One line whose escaped form will not fit a whole body. Nothing this firmware prints comes
      // near it - a log line is some fifty bytes and the body is five kilobytes - and the only way
      // out is the contract's own: the line is dropped and counted as lost, and the next turn
      // starts after it.
      LOG_W("console: line %lu of the log will not fit one post; it is dropped",
            static_cast<unsigned long>(cursor_));
      cursor_++;
      lost_++;
      return false;
    }
    cap = textLen / 2;  // fewer lines, cut where a line ends, until the body fits
  }
}

void Followed::onLogPosted(bool taken, bool notFollowing, bool refused) {
  if (!begun_ || !inFlight_) return;
  inFlight_ = false;
  if (taken) {
    // The next post starts after these lines, and what was lost has been said.
    cursor_ = sentFirst_ + sentLines_;
    linesSent_ += sentLines_;
    lost_ = 0;
    if (failing_) {
      failing_ = false;
      LOG_I("console: the followed log is getting through again");
    }
    return;
  }
  if (notFollowing) {
    // The 409: nobody is following. Exactly as a reply without `follow` ends it.
    stop();
    return;
  }
  if (refused) {
    // The 400: a field over its bound, with nothing stored. The same bytes would earn the same
    // answer, so these lines are dropped and counted as lost.
    lost_ += sentLines_;
    cursor_ = sentFirst_ + sentLines_;
    if (!failing_) {
      failing_ = true;
      LOG_W("console: the server would not store %lu line(s) of the followed log; they are dropped",
            static_cast<unsigned long>(sentLines_));
    }
    return;
  }
  // The post did not go through: the same lines go again at the next heartbeat's turn, and what
  // the ring no longer holds by then is counted in that post's `lost`.
  if (!failing_) {
    failing_ = true;
    LOG_W("console: the followed log is not getting through; the lines wait for the next heartbeat");
  }
}

void Followed::stop() {
  following_ = false;
  failing_ = false;
  cursor_ = 0;
  lost_ = 0;
  inFlight_ = false;
}

}  // namespace console
}  // namespace mm
