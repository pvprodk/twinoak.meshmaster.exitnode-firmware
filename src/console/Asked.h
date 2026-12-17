// What this board answers when MeshMaster asks it what its console would print (task p1.31-88).
//
// Thomas, 16 December, for the owner of exit node 11, who had set `log.level debug` and
// `log.frames on` from MeshMaster and found nothing to read there: *"he wished that meshmaster had
// a "remote console" for it"*. To a fixed list of commands that only print, and a restart: *"yes,
// we should add these."* The contract is meshmaster.dk's `docs/dev/exit-node-console.md` (its D-59
// and task p4.63-291); the three shapes on the wire are `agent/Envelopes.h` and
// `agent/ConfigReply.h`, and the seam is `agent/AgentLoop.h`'s `IConsoleProvider`.
//
// **It is not a console.** There is no free text: the board hands the server a list of lines in its
// heartbeat, the server may ask for one of those lines **whole**, and nothing else is run. Nothing
// that sets, erases, fetches or switches is in the list - no `set`, no `erase confirm`, no
// `update slot`, no `update fetch`, no `update apply`, no `update back` - and neither is `wifi`
// (a scan that blocks the loop for seconds) or `discover.scopes` (which starts a sweep on the air).
// `get <a key>` is not in it either: the list's `get` is *every setting*, which is what the page
// already shows, and a key named by the server would be a second way of reading one.
//
// **The list is one table, read twice** (`kAnswered` below): the heartbeat's `commands` member is
// that table, and an ask is matched against the same table - trimmed, then compared whole, by
// nothing cleverer. So a line the board never offered cannot be run, and the refusal needs no
// second list of its own that could drift.
//
// **Not from inside the heartbeat, and never while a job is in flight.** `onConsoleAsk` is called
// from inside the heartbeat, which on this board can be inside a job (`heartbeatIfOverdue` in the
// job pump), and running a report means reading the mesh's counters, the observer's slots and the
// log ring. So a reply only puts the ask down here, and `step()` - called from `loop()` beside
// `asked.step()` and `reported.step()`, and from nowhere inside a job - is what runs it, exactly as
// an update's ask and a settings ask are taken elsewhere than in the heartbeat.
//
// **One ask at a time, and the same `id` is never run twice.** The result is kept until the server
// takes it (200), cannot find it (404) or will not store it (400), and it is posted at every
// heartbeat's turn until one of those - whatever the replies in between carry.
//
// **`reboot` is answered first and done afterwards.** The result - the one line `restarting` - is
// posted, and only when that post was taken does the board restart; a 404 restarts nothing. It is
// refused in a line while an update's ask is in hand or a firmware is on trial, because a board in
// the middle of an update is not a board to restart from a web page.
//
// **Nothing of the output is edited and no report learns who asked.** What the server is sent is
// the bytes the port would have printed for that line, through the same `ConsoleHost` functions a
// person at the cable reaches - so `get` says *set* or *unset* for a secret here exactly as it does
// there, and the WiFi network's name and the server's address are in `status` here as they are
// there (meshmaster.dk's D-59: shown as printed, to the owner and an admin).
//
// **Two log lines an ask, and never a byte of the output**: the ask as it was taken, and what it
// came to.
//
// Host-portable, and held by test/test_console_asked: the reports are behind `Printer` (the
// board's `ConsoleHost` functions on a board, a stand-in in a test), the clock is a function
// pointer, and the board's half is `src/main.cpp` and `src/console/CaptureStream.h`.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <agent/AgentLoop.h>
#include <agent/ConfigReply.h>
#include <agent/Envelopes.h>
#include <agent/TextOut.h>

namespace mm {
namespace console {

// The rows of the one table, in the order the heartbeat offers them. `Count` is not a row.
enum class Row : int {
  Status = 0,
  Mesh,
  Server,
  Jobs,
  Sessions,
  Errors,
  Reboots,
  Dump,
  Update,
  Get,         // every setting, as `get` with no key prints them
  MqttStatus,  // `get mqtt.status`
  Reboot,      // the one row that is not a report
  Count,
};

constexpr int kRowCount = static_cast<int>(Row::Count);
static_assert(kRowCount <= kMaxConsoleCommands, "the server takes at most kMaxConsoleCommands rows");

// **The table.** The line each row is, as this board's own console spells it: these strings are
// what the heartbeat sends and what an ask is matched against, and there is no second copy of them
// anywhere. `src/console/Parser.h` is the grammar a person types; this is the subset the server may
// ask for.
extern const char* const kAnswered[kRowCount];

// Which row a line is, or -1 for a line this board does not answer for the server. Leading and
// trailing spaces and tabs are trimmed and the rest is compared whole: a row with anything after it
// (`status now`) is not that row, and neither is an empty line.
int rowOf(const char* line);

// **How much output this board sends.** The contract's ceiling is 8 192 bytes
// (`mm::kMaxConsoleOutputLen`) and *a board may send less*; a Heltec V3 sends at most this, which
// is the whole of every report in the table:
//
//   `dump` is the 4 096-byte log ring with three lines of its own around it, and is the largest;
//   `status` is about 2 600 bytes and `get` about 2 100 over 31 keys. So 4 096 carries every one
//   of them whole but `dump`'s header, which `cut` says.
//
// What it costs is `kBodyCap` below of static RAM and **not a byte of capture buffer**: the report
// is captured into the one buffer a call of the uplink works in (`mm::AgentClient::callScratch()`,
// task p1.32-93), which is free at the moment `step()` runs - no call is in flight, because this
// runs from `loop()` after `agent.loop()` has returned - and the JSON is written out of it into
// `kBodyCap` bytes of this object's own in the same breath.
constexpr size_t kOutputCap = 4096;

// **Where the result's JSON lives** until the server has taken it, which is across heartbeats and
// therefore across calls: the output escaped, plus the fifty-odd bytes of `at` and `cut`. A
// thousand bytes of escape room over `kOutputCap` is five hundred line endings - `dump`'s four
// kilobytes are some fifty lines - and a report that needs more than that has its output halved
// until it fits and says `cut`.
constexpr size_t kBodyCap = kOutputCap + 1024;

// The one line a refusal is, bounded: `error: ` and a sentence that may quote the line asked for,
// which the server bounds at `mm::kMaxConsoleCommandLen` characters.
constexpr size_t kRefusalCap = 160;

// Where a report comes from. On a board this is `src/main.cpp`, over the very `ConsoleHost`
// functions the serial console calls (`src/console/Console.h`); in a test it is a stand-in.
class Printer {
 public:
  // What the console prints for row `row` of `kAnswered`, into `out`. Called from `step()` and
  // from nowhere else, and never for `Row::Reboot`, which prints one line of this file's own.
  virtual void print(int row, TextOut& out) = 0;

  // Whether a job is on the air now: an ask waits for it to end rather than reading counters that
  // are moving under it.
  virtual bool jobOpen() const = 0;

  // Why `reboot` may not be done for the server now, as one phrase for the refusal line, or
  // nullptr when it may: an update's ask in hand, or a firmware on trial.
  virtual const char* whyNoReboot() const = 0;

  // Note the reason, give what waits in RAM its one try, and restart. Does not return on a board.
  virtual void reboot() = 0;

 protected:
  ~Printer() {}
};

// A bounded in-memory sink for one report: the `TextOut` every row is printed into.
//
// Two ways to be full, because the contract has two: `KeepFirst` keeps the beginning of the report
// and drops the rest, which is what `cut` means for every row; `KeepNewest` keeps the end, whole
// lines only, which is what `cut` means for `dump` - the newest lines of a log are the ones worth
// reading, and the oldest are what a 4 kB ring is already dropping.
class Capture final : public TextOut {
 public:
  enum class Keep : uint8_t { First, Newest };

  // `buf` is the caller's and holds `cap` bytes; nothing is NUL-terminated and nothing is copied
  // out. Begins a fresh capture.
  void begin(char* buf, size_t cap, Keep keep);

  void write(const char* text, size_t len) override;

  // No more is coming: a `KeepNewest` capture that wrapped is brought back into order and cut to
  // the first whole line. After this `text()` and `length()` are the bytes to send.
  void end();

  const char* text() const { return buf_ == nullptr ? nullptr : buf_ + at_; }
  size_t length() const { return len_; }
  // The report was longer than the buffer: what is held is the first of it (`KeepFirst`) or the
  // newest whole lines of it (`KeepNewest`).
  bool cut() const { return cut_; }

  // Keep only the first `len` bytes of what is held, and say it was cut. What a caller does when
  // the JSON of the whole of it would not fit the body it has.
  void shortenTo(size_t len);

 private:
  char* buf_ = nullptr;
  size_t cap_ = 0;
  size_t at_ = 0;    // where the bytes begin in `buf_`
  size_t len_ = 0;   // how many of them there are
  size_t next_ = 0;  // KeepNewest: where the next byte goes in the ring
  Keep keep_ = Keep::First;
  bool wrapped_ = false;
  bool cut_ = false;
  bool ended_ = false;
};

class Asked final : public IConsoleProvider {
 public:
  struct Seams {
    Printer* printer = nullptr;
    // UNIX seconds, or 0 while the board has no time: the result's `at`, which is when the command
    // ran by the board's own clock.
    uint32_t (*epoch)() = nullptr;
    // Where a report is captured, for the length of `step()` and no longer: on a board the one
    // buffer a call of the uplink works in, which no call holds while this runs. At least
    // `kOutputCap` bytes; a smaller one simply cuts sooner.
    char* capture = nullptr;
    size_t captureCap = 0;
  };

  void begin(const Seams& seams);

  // Every pass of `loop()`, and **never** from inside a job (the file's note above): an ask a
  // heartbeat put down is run here, and the restart `reboot` earned is taken here.
  void step();

  // Whether an ask is in hand: taken and not yet run, or run with a result the server has not
  // taken. Nothing of the wire depends on it; `test/test_console_asked` reads it.
  bool inHand() const { return ask_ != Ask::None; }

  // ---- IConsoleProvider ----
  bool describeConsole(HeartbeatConsole& out) override;
  void onConsoleAsk(const ConsoleAsk& ask) override;
  bool resultToPost(long long& id, const char*& body, size_t& len) override;
  void onConsoleResultPosted(long long id, bool taken, bool notFound, bool refused) override;

 private:
  enum class Ask : uint8_t {
    None = 0,  // nothing in hand
    Pending,   // taken, and waiting for step() to run it
    Ran,       // run, and the result is waiting for the server
  };

  // Run the ask that is waiting: capture the report (or the one refusal line), write the JSON, and
  // keep it for the next heartbeat's turn.
  void run();
  // The report of `row_` into `out`, or the refusal line this board answers instead. True when a
  // row was really run, which is what decides whether a `reboot` restarts afterwards.
  bool runInto(Capture& out);
  // The JSON of what `held` holds into `body_`, at the moment `at`, halving the output until it
  // fits and saying `cut`. False only for a body too small to hold an empty output, which this
  // object's own never is.
  bool writeBody(Capture& held, uint32_t at);

  Seams seams_;
  bool begun_ = false;

  Ask ask_ = Ask::None;
  long long askId_ = 0;
  char command_[kMaxConsoleCommandLen + 1] = {0};
  int row_ = -1;
  bool wasReboot_ = false;     // the row that ran was `reboot`: a taken post earns the restart
  bool rebootWanted_ = false;  // and the post was taken: `step()` restarts the board

  bool everRan_ = false;
  long long lastRanId_ = 0;  // the newest ask this board has run: it is never run a second time

  size_t bodyLen_ = 0;
  char body_[kBodyCap] = {0};
};

}  // namespace console
}  // namespace mm
