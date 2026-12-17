// The serial console's line parser: one line in, one Command or one refusal out.
//
// A pure function, host-portable (no Arduino), so that test/test_console_parser can hold every
// line shape and every refusal without a board. What a command *does* is src/console/Console.cpp,
// which is board-only and is the only place the parser's result is acted on.
//
// The grammar (115 200 baud, one line per command, `>` prompt):
//
//   help                     the commands and the keys
//   set <key> <value>        store a setting (the value is the rest of the line, trimmed)
//   get <key>                print a setting; a secret prints "set" or "unset"
//   get                      print every setting, one per line
//   status                   identity, radio, firmware, WiFi, time, server, heap
//   mesh                     the adverts heard: how many, and the last five with their names
//   server                   the heartbeat and the observation batches: last, next, counters
//   jobs                     the last ten jobs claimed: outcome, transactions, when
//   sessions                 the repeater logins held: class, level, age (never a secret)
//   errors                   every counter the heartbeat carries, and the ones beside it
//   reboots                  why this board last restarted, and the four before that
//   dump                     the last 4 kB of the log, oldest first
//   wifi                     scan, and the link's state
//   reboot
//   erase confirm            forget every setting (the identity stays); "confirm" is the word
//   get mqtt.presets         the broker presets a slot can take (task p1.7-26)
//   get mqtt.status          one line per broker slot: state, since, published, dropped, last error (task p1.7-27)
//   discover.scopes          the repeaters heard at zero hops, and one cycle of the scope sweep now (task p1.8-33)
//   update                   which partition table this board runs on, its application slots, and
//                            what the other slot holds (tasks p1.15-57 and p1.15-59)
//   update slot              add the second application slot to this board's table, and say to reboot
//   update fetch <id>        fetch release <id> from the server into the other slot and judge it
//   update apply             switch to the judged image and restart; it then runs on trial
//   update back              switch to whatever lies in the other slot, on trial like any other
//   get prv.key              print this board's private key, as MeshCore's own console prints it
//   set prv.key <hex>        take a private key; it is stored and used from the next restart
//
// The last two are the identity's and not a setting (task p1.31-90, src/console/PrivateKey.h):
// there is no row of settings/Keys.h for them, which is why they are verbs of their own here.
// `prvkey` is understood as another name for `prv.key`, the way `wifi.pwd` is `wifi.pass`.
//
// Since task p1.7-26 the lines of the observer firmware's Danish guide are understood as well:
// `set wifi.pwd ...` is `set wifi.pass ...` (Keys.cpp, findKey), and `set timezone ...` and
// `set bridge.source ...` - two settings this firmware has nothing to store for - are answered
// with one line each saying what it does instead (Keys.cpp, explainKey), as a Note rather than
// a refusal, so the guide typed in order ends in a valid configuration with no `error:` in it.

#pragma once

#include <cstddef>

#include "settings/Keys.h"

namespace mm {

enum class Verb : unsigned char {
  Empty,   // a blank line: nothing to do, no error
  Help,
  Set,
  Get,     // one key
  GetAll,  // every key
  Status,
  Mesh,    // the adverts heard
  Server,  // the heartbeat and the observation batches
  Jobs,      // the last ten jobs claimed
  Sessions,  // the repeater logins held
  Errors,    // the counters
  Reboots,   // why this board restarted, the last five
  Dump,      // the last 4 kB of the log ring
  Wifi,
  Reboot,
  Erase,   // only ever produced with the confirmation word present
  Note,    // a line accepted and answered with one line of explanation: `set timezone ...`
  Presets, // `get mqtt.presets`
  MqttStatus, // `get mqtt.status`
  DiscoverScopes,  // `discover.scopes`: the neighbour table, and one cycle of the scope sweep now (task p1.8-33)
  Update,      // `update`: which partition table this board runs on, and its application slots (task p1.15-57)
  UpdateSlot,  // `update slot`: add the second application slot to this board's table
  UpdateFetch, // `update fetch <id>`: fetch release <id> into the other slot and judge it (task p1.15-59)
  UpdateApply, // `update apply`: switch to the judged image and restart; it runs on trial (task p1.15-60)
  UpdateBack,  // `update back`: switch to whatever lies in the other slot, on trial like any other (task p1.16-64)
  GetPrivateKey,  // `get prv.key`: the private key as MeshCore prints it, on the cable only (task p1.31-90)
  SetPrivateKey,  // `set prv.key <hex>`: take one; `value` holds the 128 hexadecimal characters
};

struct Command {
  Verb verb = Verb::Empty;
  const KeyDef* key = nullptr;    // Set and Get
  char value[kMaxValueLen + 1] = {0};  // Set, after normalizeValue (Keys.h); UpdateFetch: the id
  const char* note = nullptr;     // Note: the line to print
};

// The longest line the console accepts, without its line ending.
constexpr size_t kMaxLineLen = 200;

struct ParseResult {
  bool ok = false;
  Command command;
  char error[160] = {0};  // one line, when !ok
};

ParseResult parseLine(const char* line);

// Whether what has been typed so far is **the value of a secret**, and is therefore echoed as one
// asterisk a character rather than as itself: `set <key> ` where the key is one of the four secrets
// of `settings/Keys.h` - by the table, so every other name of one is redacted too (`wifi.pwd` is
// `wifi.pass`) - or `set prv.key `, the private key, which is in no table at all (task p1.31-90).
//
// `len` is how many characters have been typed, without a NUL. False while the key itself is still
// being typed: a name is not a secret until the space after it has been typed.
//
// Here and not in `Console.cpp` since task p1.31-90, for the same reason `describeEverySetting` is
// in `Keys.cpp` since task p1.31-88: the rule is then one the native tests hold
// (`test/test_console_parser`, `test/test_private_key`) and not a line of a board-only file that
// nothing can reach.
bool secretValueIsBeingTyped(const char* line, size_t len);

// The confirmation word `erase` needs, so the help text and the test say the same thing.
constexpr const char* kEraseWord = "confirm";

// The four words `update` takes, for the same reason.
constexpr const char* kSlotWord = "slot";
constexpr const char* kFetchWord = "fetch";
constexpr const char* kApplyWord = "apply";
constexpr const char* kBackWord = "back";

// A release id is digits and nothing else, at most this many: it becomes a path on the wire
// (src/update/Fetch.h, releaseIdIsSane, which the board applies again before it asks).
constexpr size_t kMaxReleaseIdLen = 10;

// `set prv.key ` and 128 hexadecimal characters is 140, which is inside the 200 this console
// takes - the one line of this grammar that comes anywhere near the limit (task p1.31-90,
// deliverable 8; test/test_console_parser types the longest of them).
static_assert(sizeof("set prv.key ") - 1 + 2 * 64 <= kMaxLineLen, "set prv.key must fit one line");

}  // namespace mm
