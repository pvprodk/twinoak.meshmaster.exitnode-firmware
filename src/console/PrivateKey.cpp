#include "PrivateKey.h"

#include <cstdio>
#include <cstring>

#include <agent/Credentials.h>  // mm::wipeBytes: zeroes bytes in a way the optimiser keeps

namespace mm {
namespace console {

const char* const kPrivateKeyName = "prv.key";
const char* const kPrivateKeyAlias = "prvkey";

namespace {

// MeshCore's own alphabet, uppercase (`mesh::Utils::toHex` at the pin).
const char kHexChars[] = "0123456789ABCDEF";

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool sameBytes(const uint8_t* a, const uint8_t* b, size_t len) {
  // Not memcmp: a key is compared here, so every byte is read whatever the first one says.
  uint8_t diff = 0;
  for (size_t i = 0; i < len; i++) diff = static_cast<uint8_t>(diff | (a[i] ^ b[i]));
  return diff == 0;
}

}  // namespace

bool isPrivateKeyName(const char* name) {
  if (name == nullptr) return false;
  return std::strcmp(name, kPrivateKeyName) == 0 || std::strcmp(name, kPrivateKeyAlias) == 0;
}

void toHexUpper(char* out, const uint8_t* src, size_t len) {
  if (out == nullptr) return;
  size_t at = 0;
  for (size_t i = 0; src != nullptr && i < len; i++) {
    out[at++] = kHexChars[src[i] >> 4];
    out[at++] = kHexChars[src[i] & 0x0F];
  }
  out[at] = '\0';
}

const char* privateKeyHexRefusal(const char* text) {
  if (text == nullptr || text[0] == '\0') {
    return "set prv.key needs the key: set prv.key <128 hexadecimal characters>";
  }
  if (std::strlen(text) != kPrvKeyHexLen) {
    return "set prv.key takes the private key as exactly 128 hexadecimal characters, the way "
           "MeshCore's own `get prv.key` prints it; this is not that many";
  }
  for (size_t i = 0; i < kPrvKeyHexLen; i++) {
    if (hexValue(text[i]) < 0) {
      // The character is not quoted and its position is not given: nothing of a key is ever echoed
      // back, not even one byte of a key that was mistyped.
      return "set prv.key takes hexadecimal characters only (0-9, a-f, A-F), and this line has "
             "something else in it";
    }
  }
  return nullptr;
}

bool parsePrivateKeyHex(const char* text, uint8_t out[kPrvKeyBytes]) {
  if (out == nullptr || privateKeyHexRefusal(text) != nullptr) return false;
  for (size_t i = 0; i < kPrvKeyBytes; i++) {
    out[i] = static_cast<uint8_t>((hexValue(text[2 * i]) << 4) | hexValue(text[2 * i + 1]));
  }
  return true;
}

KeySetResult setPrivateKey(const char* hex, const IdentityKeep& keep, const uint8_t* oldPrv) {
  KeySetResult r;

  const char* why = privateKeyHexRefusal(hex);
  if (why != nullptr) {
    r.ending = KeySetEnding::BadHex;
    std::snprintf(r.line, sizeof r.line, "error: %s", why);
    return r;
  }

  uint8_t prv[kPrvKeyBytes];
  parsePrivateKeyHex(hex, prv);  // the refusal above is the whole of the shape: this cannot fail

  // The curve next, so that nothing is written for a key MeshCore itself would refuse. Its own
  // words at the pin are *Error, bad key* (src/helpers/CommonCLI.cpp:526).
  if (keep.validate == nullptr || !keep.validate(keep.ctx, prv)) {
    wipeBytes(prv, sizeof prv);
    r.ending = KeySetEnding::BadKey;
    std::snprintf(r.line, sizeof r.line,
                  "error: set %s: that is not a key this radio will take, and MeshCore's own "
                  "`set prv.key` refuses it too (Error, bad key)",
                  kPrivateKeyName);
    return r;
  }

  if (keep.store == nullptr || keep.readBack == nullptr) {
    wipeBytes(prv, sizeof prv);
    r.ending = KeySetEnding::NoStore;
    std::snprintf(r.line, sizeof r.line,
                  "error: set %s: this board has no identity store to keep a key in; nothing was stored",
                  kPrivateKeyName);
    return r;
  }

  // Written, and then **read back and compared**, because the store's own answer is not one: it
  // opens the file with "w" and returns true whenever the file merely opened. The read-back also
  // says whether the old key is still there, which is what tells a store that wrote nothing at all
  // from one that wrote half a key over it.
  const bool said = keep.store(keep.ctx, prv);
  uint8_t back[kPrvKeyBytes] = {0};
  const bool read = keep.readBack(keep.ctx, back);
  const bool kept = said && read && sameBytes(back, prv, sizeof back);
  const bool stillOld = read && oldPrv != nullptr && sameBytes(back, oldPrv, kPrvKeyBytes);
  wipeBytes(back, sizeof back);

  if (kept) {
    uint8_t pub[kPubKeyBytes] = {0};
    if (keep.derivePublic != nullptr) keep.derivePublic(keep.ctx, prv, pub);
    toHexUpper(r.publicHex, pub, sizeof pub);
    wipeBytes(prv, sizeof prv);
    r.ending = KeySetEnding::Stored;
    std::snprintf(r.line, sizeof r.line, "ok: identity %.*s, reboot to use it",
                  static_cast<int>(kShortKeyHexLen), r.publicHex);
    return r;
  }

  // It did not keep. Nothing is written back when the old key is still there - a store that would
  // not open the file wrote nothing over it - and otherwise the old key is written and read back in
  // its turn, so that the identity is never left half written and the line says which happened.
  bool asItWas = stillOld || oldPrv == nullptr;
  if (!asItWas && keep.store(keep.ctx, oldPrv)) {
    uint8_t again[kPrvKeyBytes] = {0};
    asItWas = keep.readBack(keep.ctx, again) && sameBytes(again, oldPrv, sizeof again);
    wipeBytes(again, sizeof again);
  }
  wipeBytes(prv, sizeof prv);

  if (asItWas) {
    r.ending = KeySetEnding::PutBack;
    if (oldPrv != nullptr) {
      std::snprintf(r.line, sizeof r.line,
                    "error: set %s: the key was not stored; the identity this board is running on "
                    "is back, byte for byte, and nothing changed",
                    kPrivateKeyName);
    } else {
      std::snprintf(r.line, sizeof r.line,
                    "error: set %s: the key was not stored; this board had no identity to lose and "
                    "has none now",
                    kPrivateKeyName);
    }
    return r;
  }

  r.ending = KeySetEnding::Lost;
  std::snprintf(r.line, sizeof r.line,
                "error: set %s: the key was not stored and the identity that was there could not be "
                "put back; do not restart - try again, and read `status`",
                kPrivateKeyName);
  return r;
}

}  // namespace console
}  // namespace mm
