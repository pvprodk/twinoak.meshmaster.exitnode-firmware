#include "Asked.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <agent/Log.h>

namespace mm {
namespace console {

// **The one table**, in the order the heartbeat offers the rows (the file's note). Every string is
// a line this board's own console accepts (src/console/Parser.h) and prints nothing but what it
// reads; the lines that set, erase, fetch, switch, scan or go on the air are not here, and their
// absence is the whole of the rule that refuses them.
const char* const kAnswered[kRowCount] = {
    "status",           // Row::Status
    "mesh",             // Row::Mesh
    "server",           // Row::Server
    "jobs",             // Row::Jobs
    "sessions",         // Row::Sessions
    "errors",           // Row::Errors
    "reboots",          // Row::Reboots
    "dump",             // Row::Dump
    "update",           // Row::Update - which only reads; `update slot` and the rest are not here
    "get",              // Row::Get - every setting, as `get` with no key prints them
    "get mqtt.status",  // Row::MqttStatus
    "reboot",           // Row::Reboot
};

int rowOf(const char* line) {
  if (line == nullptr) return -1;
  size_t from = 0;
  while (line[from] == ' ' || line[from] == '\t') from++;
  size_t to = from + std::strlen(line + from);
  while (to > from && (line[to - 1] == ' ' || line[to - 1] == '\t')) to--;
  const size_t len = to - from;
  if (len == 0) return -1;
  for (int i = 0; i < kRowCount; i++) {
    if (std::strlen(kAnswered[i]) == len && std::strncmp(kAnswered[i], line + from, len) == 0) return i;
  }
  return -1;
}

// ---- the capture ----------------------------------------------------------------------------

void Capture::begin(char* buf, size_t cap, Keep keep) {
  buf_ = buf;
  cap_ = buf != nullptr ? cap : 0;
  keep_ = keep;
  at_ = 0;
  len_ = 0;
  next_ = 0;
  wrapped_ = false;
  cut_ = false;
  ended_ = false;
}

void Capture::write(const char* text, size_t len) {
  if (buf_ == nullptr || cap_ == 0 || text == nullptr || ended_) return;
  if (keep_ == Keep::First) {
    const size_t room = cap_ - len_;
    const size_t take = len < room ? len : room;
    if (take > 0) std::memcpy(buf_ + len_, text, take);
    len_ += take;
    if (take < len) cut_ = true;
    return;
  }
  // KeepNewest: the buffer is a ring and the oldest bytes are the ones overwritten, so what is
  // held at the end is the end of the report. Only the last `cap_` bytes can survive, so a chunk
  // longer than that is written from its own tail.
  const char* from = text;
  if (len > cap_) {
    from = text + (len - cap_);
    len = cap_;
    wrapped_ = true;
    cut_ = true;
  }
  for (size_t i = 0; i < len; i++) {
    buf_[next_] = from[i];
    next_++;
    if (next_ == cap_) {
      next_ = 0;
      wrapped_ = true;
      cut_ = true;
    }
  }
  len_ = wrapped_ ? cap_ : next_;
}

void Capture::end() {
  if (ended_) return;
  ended_ = true;
  if (buf_ == nullptr || keep_ == Keep::First || !wrapped_) return;
  // The ring, back into order: the oldest byte is the one the next write would have taken.
  std::rotate(buf_, buf_ + next_, buf_ + cap_);
  at_ = 0;
  len_ = cap_;
  // And whole lines only, as `dump` on the cable prints whole lines: the first byte handed over is
  // the one after the first newline, so the output never starts mid-word.
  for (size_t i = 0; i < len_; i++) {
    if (buf_[i] == '\n') {
      at_ = i + 1;
      len_ -= at_;
      return;
    }
  }
  // No newline at all in four kilobytes: there is no whole line to keep, so keep what there is.
}

void Capture::shortenTo(size_t len) {
  if (len >= len_) return;
  // Each mode keeps its own end of the report, here as everywhere: the first of it, or the newest
  // of it.
  if (keep_ == Keep::Newest) at_ += len_ - len;
  len_ = len;
  cut_ = true;
}

// ---- the provider ---------------------------------------------------------------------------

void Asked::begin(const Seams& seams) {
  seams_ = seams;
  begun_ = seams.printer != nullptr && seams.capture != nullptr && seams.captureCap > 0;
  if (!begun_) {
    LOG_W("console: no seams; this board answers nothing for the server");
  }
}

bool Asked::describeConsole(HeartbeatConsole& out) {
  if (!begun_) return false;  // a build with no seams is a board whose console is its cable's
  out.commands = kAnswered;
  out.commandCount = kRowCount;
  return true;
}

void Asked::onConsoleAsk(const ConsoleAsk& ask) {
  if (!begun_) return;
  // The same `id` again is **not run again** (the contract): the result this board kept is what
  // goes, and it is posted at every heartbeat's turn until the server has taken it, cannot find it
  // or will not store it.
  if (everRan_ && ask.id == lastRanId_) return;
  if (ask_ != Ask::None) {
    // One board has one ask at a time and a person makes every one, so this is a server that has
    // not heard the result of the one in hand. Nothing is dropped: that result still goes.
    LOG_D("console: ask %lld came while ask %lld is still in hand; it is left to the server", ask.id, askId_);
    return;
  }
  askId_ = ask.id;
  std::snprintf(command_, sizeof command_, "%s", ask.command);
  row_ = rowOf(command_);
  ask_ = Ask::Pending;
  // The first of the two lines an ask writes, and the output is in neither of them.
  LOG_I("console: %s asked for by the server (ask %lld)", command_, askId_);
}

void Asked::step() {
  if (!begun_) return;
  // The restart `reboot` earned, once its result was taken: here and not in the call's own answer,
  // so that a board restarts from the loop and not from inside the uplink.
  if (rebootWanted_) {
    rebootWanted_ = false;
    LOG_W("console: restarting, as the server asked (ask %lld)", askId_);
    seams_.printer->reboot();  // does not return on a board
    return;
  }
  if (ask_ != Ask::Pending) return;
  // An ask waits for a job to end: a report read while a job is on the air is a report of counters
  // moving under it, and `loop()` does not run during a claim in any case.
  if (seams_.printer->jobOpen()) return;
  run();
}

bool Asked::runInto(Capture& out) {
  char line[kRefusalCap];
  if (row_ < 0) {
    // Not in this board's own list, so nothing is run: one line beginning `error:`, as a refusal on
    // the console is. The line asked for is quoted, which the server bounds at 32 characters and
    // the reply parser refused a control character in.
    std::snprintf(line, sizeof line, "error: %s is not a line this board answers for the server", command_);
    out.println(line);
    return false;
  }
  if (row_ == static_cast<int>(Row::Reboot)) {
    if (const char* why = seams_.printer->whyNoReboot()) {
      std::snprintf(line, sizeof line, "error: %s", why);
      out.println(line);
      return false;
    }
    // Answered first and done afterwards: the one line the contract names, and the restart waits
    // for the post to be taken.
    out.println("restarting");
    return true;
  }
  seams_.printer->print(row_, out);
  return true;
}

bool Asked::writeBody(Capture& held, uint32_t at) {
  for (;;) {
    ConsoleResult result;
    result.at = at;
    result.output = held.text();
    result.outputLen = held.length();
    result.cut = held.cut();
    bodyLen_ = writeConsoleResult(result, body_, sizeof body_);
    if (bodyLen_ > 0) return true;
    if (held.length() == 0) return false;  // a body too small for an empty output: not this one
    held.shortenTo(held.length() / 2);
  }
}

void Asked::run() {
  const uint32_t at = seams_.epoch != nullptr ? seams_.epoch() : 0;
  Capture held;
  // `dump` keeps the newest whole lines when it does not fit, as the contract has it; every other
  // row keeps the first of its report.
  held.begin(seams_.capture, seams_.captureCap < kOutputCap ? seams_.captureCap : kOutputCap,
             row_ == static_cast<int>(Row::Dump) ? Capture::Keep::Newest : Capture::Keep::First);
  const bool ranARow = runInto(held);
  held.end();

  ask_ = Ask::Ran;
  everRan_ = true;
  lastRanId_ = askId_;
  wasReboot_ = ranARow && row_ == static_cast<int>(Row::Reboot);

  if (!writeBody(held, at)) {
    LOG_E("console: the result of ask %lld could not be written at all; nothing goes out", askId_);
    ask_ = Ask::None;
    wasReboot_ = false;
    return;
  }
  // The second of the two lines, and the output is in neither of them: how much was answered, and
  // whether the board had more than it sent.
  LOG_I("console: ask %lld (%s) answered, %u byte(s)%s", askId_, command_,
        static_cast<unsigned>(held.length()), held.cut() ? ", cut" : "");
}

bool Asked::resultToPost(long long& id, const char*& body, size_t& len) {
  if (ask_ != Ask::Ran || bodyLen_ == 0) return false;
  id = askId_;
  body = body_;
  len = bodyLen_;
  return true;
}

void Asked::onConsoleResultPosted(long long id, bool taken, bool notFound, bool refused) {
  if (!begun_ || ask_ != Ask::Ran || id != askId_) return;
  // False three times is a post that did not go through: the result waits for the next heartbeat's
  // turn, whatever the replies in between carry.
  if (!taken && !notFound && !refused) return;
  ask_ = Ask::None;
  bodyLen_ = 0;
  // Taken, and the row was `reboot`: the board restarts at the next pass of `loop()`. A 404 or a
  // 400 restarts nothing - the server never heard the answer, so nobody is waiting for the board to
  // come back.
  if (taken && wasReboot_) rebootWanted_ = true;
  wasReboot_ = false;
}

}  // namespace console
}  // namespace mm
