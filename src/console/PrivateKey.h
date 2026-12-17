// The private key over USB (task p1.31-90): `get prv.key` and `set prv.key <hex>`, on the cable
// and nowhere else.
//
// Thomas, 16 December, for the owner of exit node 11: *"He also requested that he could retrive
// the privatekey via USB? I know you can do this on native meshcore and it is very nice to have
// when upgrading hardware. Can we make a task for that aswell? get/set prvkey"*
//
// An exit node's key is what its repeaters hold in their access lists and what meshmaster.dk knows
// it by, so a board that dies takes every association with it. MeshCore's own firmware prints the
// key on its serial console and takes one there (`src/helpers/CommonCLI.cpp` at the pin, lines 512
// and 724), and this board gets the same two commands with the same bytes in the same hex, so a
// key read off a MeshCore node can be set here and the other way round.
//
// **It is not a setting.** There is no row of `src/settings/Keys.h` for it: `get` with no key does
// not print it, the report to meshmaster.dk does not carry it, an ask from the server cannot reach
// it (`src/console/Asked.h`'s list does not hold it, so `get prv.key` from the server is refused in
// one line) and `erase confirm` does not forget it. The two commands are the parser's own verbs.
//
// **Nowhere but the reply on the port.** Not the log, not the 4 kB ring, not the display, not the
// heartbeat, not an answer to the server. This file names none of those and `test_private_key`'s
// rail reads it, and the two functions of `src/main.cpp` between its sentinels, for their names.
//
// **It is used from the next restart.** Taking a key writes `_main` through the very
// `IdentityStore` MeshCore keeps an identity in; the mesh, the observer's sign-in and the
// heartbeat go on running on the key they started with, and `status`' identity line says a new one
// is stored until the board is restarted.
//
// Host-portable: the hex, the refusals and the whole order of a `set` are here, behind the four
// seams of `IdentityKeep` below (MeshCore's `LocalIdentity` on a board, a stand-in in a test), and
// `test/test_private_key` holds every one of them.

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mm {
namespace console {

// MeshCore's own two sizes (`src/MeshCore.h` at the pin: PRV_KEY_SIZE 64, PUB_KEY_SIZE 32), and the
// hex a private key is printed and typed as.
constexpr size_t kPrvKeyBytes = 64;
constexpr size_t kPubKeyBytes = 32;
constexpr size_t kPrvKeyHexLen = 2 * kPrvKeyBytes;  // 128

// What `status` and a taken `set` name a key by: the first twelve characters of its public key's
// hex, which is what the exit node's page shows as well.
constexpr size_t kShortKeyHexLen = 12;

// The one line either command answers with, bounded.
constexpr size_t kKeyLineCap = 160;

// `prv.key`, as MeshCore spells it, and `prvkey`, as Thomas wrote it - the way `wifi.pwd` is
// another name for `wifi.pass` (`src/settings/Keys.cpp`, findKey). Exact and case-sensitive, like
// every other name this console takes.
bool isPrivateKeyName(const char* name);
extern const char* const kPrivateKeyName;    // "prv.key"
extern const char* const kPrivateKeyAlias;   // "prvkey"

// Hex as MeshCore writes it: uppercase, no separator, `len * 2` characters and a NUL
// (`mesh::Utils::toHex` at the pin, whose `hex_chars` is "0123456789ABCDEF"). `out` holds at least
// `2 * len + 1` bytes.
void toHexUpper(char* out, const uint8_t* src, size_t len);

// Why this text is not a private key, as one sentence with no `error: ` in front of it, or nullptr
// when it is one. The length and the digits only - whether the **key** is one MeshCore would take
// is `IdentityKeep::validate` below, because that needs the curve.
//
// One function, two callers: the parser refuses the shape of a typed line with it
// (`src/console/Parser.cpp`) and `setPrivateKey` refuses it again before anything is stored, so
// there is one sentence for each refusal and not two that could drift.
const char* privateKeyHexRefusal(const char* text);

// `text` as 64 bytes, having passed `privateKeyHexRefusal`. False, and `out` untouched, when it
// has not.
bool parsePrivateKeyHex(const char* text, uint8_t out[kPrvKeyBytes]);

// Where a key is kept, and what the curve says about one. On a board every one of these is
// MeshCore's own code (`mesh::LocalIdentity` and `IdentityStore` at the pin, wired in
// `src/main.cpp`); in a test they are stand-ins, and one of them fails.
struct IdentityKeep {
  // The public key of a private key, as `LocalIdentity::readFrom(src, PRV_KEY_SIZE)` derives it.
  void (*derivePublic)(void* ctx, const uint8_t prv[kPrvKeyBytes], uint8_t pub[kPubKeyBytes]) = nullptr;
  // Whether MeshCore would take this private key: `LocalIdentity::validatePrivateKey` at the pin,
  // which derives the public key, refuses a 0x00 or 0xFF first byte and checks that the key does
  // an ECDH exchange with MeshCore's own test keypair.
  bool (*validate)(void* ctx, const uint8_t prv[kPrvKeyBytes]) = nullptr;
  // Write the key as `_main`, through the identity store. nullptr is a board with no store at all.
  bool (*store)(void* ctx, const uint8_t prv[kPrvKeyBytes]) = nullptr;
  // Read `_main` back as it now stands: the 64 private bytes. False when there is nothing to read
  // or it is not a key's worth of bytes.
  bool (*readBack)(void* ctx, uint8_t prv[kPrvKeyBytes]) = nullptr;
  void* ctx = nullptr;
};

// How a `set prv.key` ended. The order is the order it is decided in, and each one is one line.
enum class KeySetEnding : uint8_t {
  Stored = 0,   // written, read back and compared: the board is the new identity from its next restart
  BadHex,       // not 128 hexadecimal characters (`privateKeyHexRefusal`)
  BadKey,       // MeshCore would not take it: *Error, bad key* at the pin
  NoStore,      // no identity store on this board at all: nothing to keep it in
  PutBack,      // nothing was kept, and the identity that was there is still there byte for byte
  Lost,         // the store took it, did not keep it, and the old key could not be put back either
};

struct KeySetResult {
  KeySetEnding ending = KeySetEnding::BadHex;
  // The one line the console answers with, `ok: ` or `error: ` and all: what a person reads and
  // what the test holds.
  char line[kKeyLineCap] = {0};
  // The new key's public key as hex, when it was stored, and empty otherwise. `status` keeps the
  // first `kShortKeyHexLen` of it until the board restarts.
  char publicHex[2 * kPubKeyBytes + 1] = {0};
  bool stored() const { return ending == KeySetEnding::Stored; }
};

// Take `hex` as this board's identity from its next restart.
//
// The order, and why: the shape is refused first, then the curve (nothing is written for a key
// MeshCore would not take), then the key is written, **read back and compared byte for byte**.
// MeshCore's `IdentityStore::save` opens the file with "w" - it truncates before it writes and
// returns true whenever the file merely opened (`src/helpers/IdentityStore.cpp` at the pin) - so
// a write that fails halfway leaves `_main` holding neither key, and the read-back is the only way
// to know. When it does not match, `oldPrv` is written back and read back in its turn, so that a
// failed `set` leaves the board the identity it was; the line says which of the two happened and
// never claims a key was stored when it was not.
//
// `oldPrv` is the 64 private bytes of the identity the board is running on, or nullptr for a board
// that has none (no radio, no identity made). Every buffer this function parses the key into is
// wiped before it returns, whatever the ending.
KeySetResult setPrivateKey(const char* hex, const IdentityKeep& keep, const uint8_t* oldPrv);

}  // namespace console
}  // namespace mm
