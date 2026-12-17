// The private key over USB (task p1.31-90): `get prv.key` and `set prv.key <hex>`, on the cable and
// nowhere else.
//
// Every rule of src/console/PrivateKey.h is here, over MeshCore's **own** ed25519 at the pin
// (lib/ed25519, compiled into this build by tools/pio/meshcore_private_libs.py), so that a key made
// the way MeshCore makes one is printed, parsed and taken here and comes back the same identity:
//
//   the hex is MeshCore's - uppercase, 128 characters for 64 bytes (mesh::Utils::toHex);
//   the printed key rebuilds the public key the board is known by (ed25519_derive_pub, which is
//     what LocalIdentity::readFrom(src, PRV_KEY_SIZE) calls);
//   every refusal is one `error:` line and stores nothing;
//   a store that fails - refuses, writes nothing, writes half a key - leaves `_main` byte for byte
//     what it was, because the key is read back and compared and the old one is put back;
//   the key is used from the next restart and not this one;
//   it is no row of the key table: `get`, the settings report, an ask from the server and
//     `erase confirm` all leave it alone;
//   and the files the key's bytes pass through name neither the log, nor the ring, nor the uplink -
//     a rail in test/test_credentials' manner, with a planted log call to prove it bites.

#include <gtest/gtest.h>

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <ed_25519.h>  // MeshCore's lib/ed25519 at the pin

#include "console/Asked.h"
#include "console/Parser.h"
#include "console/PrivateKey.h"
#include "settings/Keys.h"

#ifndef PROJECT_DIR
#error "PROJECT_DIR must be defined; platformio.ini's [env:native] does it"
#endif

namespace fs = std::filesystem;

using mm::console::IdentityKeep;
using mm::console::KeySetEnding;
using mm::console::KeySetResult;
using mm::console::kPrvKeyBytes;
using mm::console::kPrvKeyHexLen;
using mm::console::kPubKeyBytes;

namespace {

std::string readFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  EXPECT_TRUE(in.good()) << "cannot read " << p.generic_string();
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Hex written here and not by the code under test, so the two are compared and not one of them with
// itself. Uppercase, as MeshCore's `hex_chars` is (src/Utils.cpp:177 at the pin).
std::string hexOf(const uint8_t* src, size_t len) {
  static const char* kDigits = "0123456789ABCDEF";
  std::string out;
  for (size_t i = 0; i < len; i++) {
    out.push_back(kDigits[src[i] >> 4]);
    out.push_back(kDigits[src[i] & 0x0F]);
  }
  return out;
}

// MeshCore's own validation, transcribed from src/Identity.cpp at the pin (a2921870,
// `LocalIdentity::validatePrivateKey`, lines 78-120): the derived public key may begin with neither
// 0x00 nor 0xFF, and the key has to reach the same shared secret as MeshCore's known-good test
// client keypair from both ends. On a board this is that very function (src/main.cpp,
// `keyValidate`); here it cannot be, because MeshCore's src/ is lib_ignored in [env:native] and
// only its lib/ed25519 is compiled - so it is copied, with the two constants, and the round trip of
// `AKeyMadeTheWayMeshCoreMakesOneIsTaken` is what holds the copy to the original.
bool meshcoreValidate(const uint8_t* prv) {
  uint8_t pub[32];
  ed25519_derive_pub(pub, prv);
  if (pub[0] == 0x00 || pub[0] == 0xFF) return false;

  static const uint8_t kTestClientPrv[64] = {
      0x70, 0x65, 0xe1, 0x8f, 0xd9, 0xfa, 0xbb, 0x70, 0xc1, 0xed, 0x90, 0xdc, 0xa1, 0x99, 0x07, 0xde,
      0x69, 0x8c, 0x88, 0xb7, 0x09, 0xea, 0x14, 0x6e, 0xaf, 0xd9, 0x3d, 0x9b, 0x83, 0x0c, 0x7b, 0x60,
      0xc4, 0x68, 0x11, 0x93, 0xc7, 0x9b, 0xbc, 0x39, 0x94, 0x5b, 0xa8, 0x06, 0x41, 0x04, 0xbb, 0x61,
      0x8f, 0x8f, 0xd7, 0xa8, 0x4a, 0x0a, 0xf6, 0xf5, 0x70, 0x33, 0xd6, 0xe8, 0xdd, 0xcd, 0x64, 0x71};
  static const uint8_t kTestClientPub[32] = {
      0x1e, 0xc7, 0x71, 0x75, 0xb0, 0x91, 0x8e, 0xd2, 0x06, 0xf9, 0xae, 0x04, 0xec, 0x13, 0x6d, 0x6d,
      0x5d, 0x43, 0x15, 0xbb, 0x26, 0x30, 0x54, 0x27, 0xf6, 0x45, 0xb4, 0x92, 0xe9, 0x35, 0x0c, 0x10};

  uint8_t ss1[32], ss2[32];
  ed25519_key_exchange(ss1, kTestClientPub, prv);
  ed25519_key_exchange(ss2, pub, kTestClientPrv);
  if (std::memcmp(ss1, ss2, 32) != 0) return false;
  for (int i = 0; i < 32; i++) {
    if (ss1[i] != 0) return true;
  }
  return false;
}

// A keypair made the way MeshCore makes one: `LocalIdentity(RNG*)` draws a seed and calls
// `ed25519_create_keypair` (src/Identity.cpp:72-76 at the pin).
struct KeyPair {
  uint8_t prv[kPrvKeyBytes] = {0};
  uint8_t pub[kPubKeyBytes] = {0};
};

KeyPair keyPairFromSeed(uint8_t first) {
  uint8_t seed[32];
  for (int i = 0; i < 32; i++) seed[i] = static_cast<uint8_t>(first + i);
  KeyPair k;
  ed25519_create_keypair(k.pub, k.prv, seed);
  return k;
}

// ---------------------------------------------------------------- a board behind the four seams

// What a board is, to this file: a file that holds `_main` and an identity that is running. The two
// are separate on purpose - that separation **is** deliverable 4 - and a restart is the one line
// `restart()` below.
struct FakeBoard {
  enum class Fail {
    None,
    Refuse,    // the store will not open the file: it says no and writes nothing
    Truncate,  // the file opened and nothing was written - MeshCore's save says true for this
    Half,      // half a key was written over the old one, and the file says true
  };

  std::vector<uint8_t> file;     // the 64 private bytes of `/identity/_main.id`, empty for none
  std::vector<uint8_t> running;  // the 64 the mesh, the observer and the heartbeat are on
  Fail fail = Fail::None;
  int stores = 0;
  int failsLeft = 0;  // how many stores fail; the rest work

  void boot(const KeyPair& k) {
    file.assign(k.prv, k.prv + kPrvKeyBytes);
    running = file;
  }
  void restart() { running = file; }
  std::string runningPublicHex() const {
    if (running.size() != kPrvKeyBytes) return "";
    uint8_t pub[kPubKeyBytes];
    ed25519_derive_pub(pub, running.data());
    return hexOf(pub, sizeof pub);
  }
};

void seamDerivePublic(void*, const uint8_t* prv, uint8_t* pub) { ed25519_derive_pub(pub, prv); }
bool seamValidate(void*, const uint8_t* prv) { return meshcoreValidate(prv); }
bool seamRefuseKey(void*, const uint8_t*) { return false; }

bool seamStore(void* ctx, const uint8_t* prv) {
  FakeBoard& b = *static_cast<FakeBoard*>(ctx);
  b.stores++;
  const bool failing = b.fail != FakeBoard::Fail::None && b.failsLeft > 0;
  if (failing) b.failsLeft--;
  if (!failing) {
    b.file.assign(prv, prv + kPrvKeyBytes);
    return true;
  }
  switch (b.fail) {
    case FakeBoard::Fail::Refuse:
      return false;  // nothing is written and the old bytes are untouched
    case FakeBoard::Fail::Truncate:
      b.file.clear();
      return true;  // MeshCore's IdentityStore::save returns true whenever the file merely opened
    case FakeBoard::Fail::Half:
      b.file.assign(prv, prv + kPrvKeyBytes / 2);
      return true;
    case FakeBoard::Fail::None:
      break;
  }
  return true;
}

bool seamReadBack(void* ctx, uint8_t* prv) {
  const FakeBoard& b = *static_cast<const FakeBoard*>(ctx);
  if (b.file.size() != kPrvKeyBytes) return false;
  std::memcpy(prv, b.file.data(), kPrvKeyBytes);
  return true;
}

IdentityKeep keepOver(FakeBoard& b) {
  IdentityKeep keep;
  keep.derivePublic = &seamDerivePublic;
  keep.validate = &seamValidate;
  keep.store = &seamStore;
  keep.readBack = &seamReadBack;
  keep.ctx = &b;
  return keep;
}

// Every refusal is **one** line and it begins `error:`.
void expectOneErrorLine(const KeySetResult& r) {
  const std::string line(r.line);
  EXPECT_EQ(line.rfind("error: ", 0), 0u) << line;
  EXPECT_EQ(line.find('\n'), std::string::npos) << line;
  EXPECT_EQ(line.find('\r'), std::string::npos) << line;
  EXPECT_FALSE(r.stored());
}

}  // namespace

// ================================================================ the hex, as MeshCore writes it

TEST(TheHex, TheTwoSizesAreMeshCoresOwn) {
  // src/MeshCore.h at the pin: PRV_KEY_SIZE 64, PUB_KEY_SIZE 32.
  EXPECT_EQ(kPrvKeyBytes, 64u);
  EXPECT_EQ(kPubKeyBytes, 32u);
  EXPECT_EQ(kPrvKeyHexLen, 128u);
}

TEST(TheHex, ItIsUppercaseAndUnseparatedAsMeshCorePrintsIt) {
  const uint8_t bytes[4] = {0x00, 0x0f, 0xab, 0xff};
  char out[9] = {0};
  mm::console::toHexUpper(out, bytes, sizeof bytes);
  EXPECT_STREQ(out, "000FABFF");
}

TEST(TheHex, TheKeyGoesToHexAndBackByteForByte) {
  const KeyPair k = keyPairFromSeed(1);
  char hex[kPrvKeyHexLen + 1] = {0};
  mm::console::toHexUpper(hex, k.prv, kPrvKeyBytes);
  EXPECT_EQ(std::string(hex), hexOf(k.prv, kPrvKeyBytes));

  uint8_t back[kPrvKeyBytes] = {0};
  ASSERT_TRUE(mm::console::parsePrivateKeyHex(hex, back));
  EXPECT_EQ(0, std::memcmp(back, k.prv, kPrvKeyBytes));
}

TEST(TheHex, LowercaseIsTakenTooBecauseMeshCoresFromHexTakesEither) {
  const KeyPair k = keyPairFromSeed(2);
  std::string lower = hexOf(k.prv, kPrvKeyBytes);
  for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  uint8_t back[kPrvKeyBytes] = {0};
  ASSERT_TRUE(mm::console::parsePrivateKeyHex(lower.c_str(), back));
  EXPECT_EQ(0, std::memcmp(back, k.prv, kPrvKeyBytes));
}

TEST(TheHex, BothSpellingsAreUnderstood) {
  // `prv.key` as MeshCore has it and `prvkey` as Thomas wrote it, the way `wifi.pwd` is `wifi.pass`.
  EXPECT_TRUE(mm::console::isPrivateKeyName("prv.key"));
  EXPECT_TRUE(mm::console::isPrivateKeyName("prvkey"));
  EXPECT_FALSE(mm::console::isPrivateKeyName("prv_key"));
  EXPECT_FALSE(mm::console::isPrivateKeyName("PRV.KEY"));
  EXPECT_FALSE(mm::console::isPrivateKeyName("prv.keys"));
  EXPECT_FALSE(mm::console::isPrivateKeyName(""));
  EXPECT_FALSE(mm::console::isPrivateKeyName(nullptr));
}

// ================================================================ what `get prv.key` prints

TEST(ThePrintedKey, ThePrintedKeyRebuildsTheBoardsIdentity) {
  // Deliverable 1: the text `get prv.key` prints, read back as MeshCore reads one - 64 bytes, and
  // the public key derived from them - is the key the board is known by.
  const KeyPair k = keyPairFromSeed(3);
  char printed[kPrvKeyHexLen + 1] = {0};
  mm::console::toHexUpper(printed, k.prv, kPrvKeyBytes);
  ASSERT_EQ(std::strlen(printed), kPrvKeyHexLen);

  uint8_t prv[kPrvKeyBytes] = {0};
  ASSERT_TRUE(mm::console::parsePrivateKeyHex(printed, prv));
  uint8_t pub[kPubKeyBytes] = {0};
  ed25519_derive_pub(pub, prv);  // what LocalIdentity::readFrom(src, PRV_KEY_SIZE) does
  EXPECT_EQ(hexOf(pub, sizeof pub), hexOf(k.pub, sizeof k.pub));
}

TEST(ThePrintedKey, AKeyMadeTheWayMeshCoreMakesOneIsTaken) {
  // And the other way round: a key MeshCore's own code produced, in MeshCore's own hex, is stored
  // here and the identity that comes of it is the one that key belongs to.
  const KeyPair k = keyPairFromSeed(4);
  FakeBoard board;
  board.boot(keyPairFromSeed(5));
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r =
      mm::console::setPrivateKey(hexOf(k.prv, kPrvKeyBytes).c_str(), keep, board.running.data());
  ASSERT_EQ(r.ending, KeySetEnding::Stored) << r.line;
  EXPECT_EQ(std::string(r.publicHex), hexOf(k.pub, sizeof k.pub));
  ASSERT_EQ(board.file.size(), kPrvKeyBytes);
  EXPECT_EQ(0, std::memcmp(board.file.data(), k.prv, kPrvKeyBytes));
}

// ================================================================ the refusals (deliverable 2)

TEST(TheRefusals, EachIsOneErrorLineAndStoresNothing) {
  const KeyPair k = keyPairFromSeed(6);
  const std::string good = hexOf(k.prv, kPrvKeyBytes);

  struct Case {
    const char* what;
    std::string text;
  };
  const std::vector<Case> cases = {
      {"nothing at all", ""},
      {"one character short", good.substr(0, kPrvKeyHexLen - 1)},
      {"one character long", good + "0"},
      {"a public key's length", hexOf(k.pub, kPubKeyBytes)},
      {"not hexadecimal", good.substr(0, kPrvKeyHexLen - 1) + "g"},
      {"a space in it", good.substr(0, kPrvKeyHexLen - 1) + " "},
  };

  for (const Case& c : cases) {
    FakeBoard board;
    board.boot(keyPairFromSeed(7));
    const std::vector<uint8_t> before = board.file;
    const IdentityKeep keep = keepOver(board);

    const KeySetResult r = mm::console::setPrivateKey(c.text.c_str(), keep, board.running.data());
    EXPECT_EQ(r.ending, KeySetEnding::BadHex) << c.what << ": " << r.line;
    expectOneErrorLine(r);
    EXPECT_EQ(board.stores, 0) << c.what << ": nothing may be written for a line like this";
    EXPECT_EQ(board.file, before) << c.what;
    EXPECT_STREQ(r.publicHex, "") << c.what;
  }
}

TEST(TheRefusals, TheWrongLengthAndTheWrongCharactersSayWhichItWas) {
  const KeyPair k = keyPairFromSeed(8);
  const std::string good = hexOf(k.prv, kPrvKeyBytes);
  EXPECT_EQ(mm::console::privateKeyHexRefusal(good.c_str()), nullptr);

  const std::string shortOne = good.substr(0, 10);
  const std::string notHex = good.substr(0, kPrvKeyHexLen - 1) + "z";
  ASSERT_NE(mm::console::privateKeyHexRefusal(shortOne.c_str()), nullptr);
  ASSERT_NE(mm::console::privateKeyHexRefusal(notHex.c_str()), nullptr);
  EXPECT_NE(std::string(mm::console::privateKeyHexRefusal(shortOne.c_str())).find("128"),
            std::string::npos);
  EXPECT_NE(std::string(mm::console::privateKeyHexRefusal(notHex.c_str())).find("hexadecimal"),
            std::string::npos);
  EXPECT_NE(std::string(mm::console::privateKeyHexRefusal("")).find("needs the key"),
            std::string::npos);
  EXPECT_NE(std::string(mm::console::privateKeyHexRefusal(nullptr)).find("needs the key"),
            std::string::npos);

  // And no refusal quotes a character of what was typed: a mistyped key is still a key.
  for (const std::string& text : {shortOne, notHex}) {
    const std::string why = mm::console::privateKeyHexRefusal(text.c_str());
    EXPECT_EQ(why.find(good.substr(0, 8)), std::string::npos) << why;
  }
}

TEST(TheRefusals, AKeyMeshCoreWouldNotTakeIsRefusedForItsOwnReasonAndStoresNothing) {
  // MeshCore refuses a private key whose public key begins 0x00 or 0xFF (Identity.cpp:81 at the
  // pin, the same two bytes `setUpIdentity` draws again for). One is found by trying seeds, so the
  // key under test really is one of those and not a made-up string of bytes.
  KeyPair bad;
  bool found = false;
  for (int seed = 0; seed < 4096 && !found; seed++) {
    uint8_t s[32];
    for (int i = 0; i < 32; i++) s[i] = static_cast<uint8_t>(seed * 7 + i);
    ed25519_create_keypair(bad.pub, bad.prv, s);
    found = (bad.pub[0] == 0x00 || bad.pub[0] == 0xFF);
  }
  ASSERT_TRUE(found) << "no key with a reserved first byte was found to test with";
  EXPECT_FALSE(meshcoreValidate(bad.prv));

  FakeBoard board;
  board.boot(keyPairFromSeed(9));
  const std::vector<uint8_t> before = board.file;
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r =
      mm::console::setPrivateKey(hexOf(bad.prv, kPrvKeyBytes).c_str(), keep, board.running.data());
  EXPECT_EQ(r.ending, KeySetEnding::BadKey) << r.line;
  expectOneErrorLine(r);
  EXPECT_NE(std::string(r.line).find("bad key"), std::string::npos) << r.line;
  EXPECT_EQ(board.stores, 0);
  EXPECT_EQ(board.file, before);
}

TEST(TheRefusals, AKeyTheCurveRefusesIsNeverWritten) {
  const KeyPair k = keyPairFromSeed(10);
  FakeBoard board;
  board.boot(keyPairFromSeed(11));
  IdentityKeep keep = keepOver(board);
  keep.validate = &seamRefuseKey;

  const KeySetResult r =
      mm::console::setPrivateKey(hexOf(k.prv, kPrvKeyBytes).c_str(), keep, board.running.data());
  EXPECT_EQ(r.ending, KeySetEnding::BadKey) << r.line;
  expectOneErrorLine(r);
  EXPECT_EQ(board.stores, 0);
}

TEST(TheRefusals, NoIdentityStoreToKeepItInIsOneLineToo) {
  const KeyPair k = keyPairFromSeed(12);
  FakeBoard board;
  board.boot(keyPairFromSeed(13));
  IdentityKeep keep = keepOver(board);
  keep.store = nullptr;

  const KeySetResult r =
      mm::console::setPrivateKey(hexOf(k.prv, kPrvKeyBytes).c_str(), keep, board.running.data());
  EXPECT_EQ(r.ending, KeySetEnding::NoStore) << r.line;
  expectOneErrorLine(r);
  EXPECT_NE(std::string(r.line).find("no identity store"), std::string::npos) << r.line;
  EXPECT_EQ(board.stores, 0);
}

// ================================================================ a store that fails (3)

TEST(TheStore, AFailedStoreLeavesMainByteForByteWhatItWas) {
  // The three ways MeshCore's IdentityStore can fail a write, each one tried over a board that was
  // running an identity: the file has to hold the very bytes it held before, and the answer has to
  // say the key was not stored.
  const KeyPair fresh = keyPairFromSeed(14);
  for (const FakeBoard::Fail how :
       {FakeBoard::Fail::Refuse, FakeBoard::Fail::Truncate, FakeBoard::Fail::Half}) {
    FakeBoard board;
    board.boot(keyPairFromSeed(15));
    const std::vector<uint8_t> before = board.file;
    board.fail = how;
    board.failsLeft = 1;  // the write of the new key fails; putting the old one back works
    const IdentityKeep keep = keepOver(board);

    const KeySetResult r = mm::console::setPrivateKey(hexOf(fresh.prv, kPrvKeyBytes).c_str(), keep,
                                                      board.running.data());
    EXPECT_EQ(r.ending, KeySetEnding::PutBack) << static_cast<int>(how) << ": " << r.line;
    expectOneErrorLine(r);
    EXPECT_NE(std::string(r.line).find("was not stored"), std::string::npos) << r.line;
    EXPECT_EQ(board.file, before) << static_cast<int>(how) << ": `_main` is not what it was";
    EXPECT_EQ(board.running, before) << "and the board is still running on it";
  }
}

TEST(TheStore, AStoreThatWroteNothingAtAllIsNotWrittenBackOver) {
  // A store that would not open the file wrote nothing, so the old key is still there and nothing
  // is written back: one store call, not two.
  const KeyPair fresh = keyPairFromSeed(16);
  FakeBoard board;
  board.boot(keyPairFromSeed(17));
  const std::vector<uint8_t> before = board.file;
  board.fail = FakeBoard::Fail::Refuse;
  board.failsLeft = 1;
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r = mm::console::setPrivateKey(hexOf(fresh.prv, kPrvKeyBytes).c_str(), keep,
                                                    board.running.data());
  EXPECT_EQ(r.ending, KeySetEnding::PutBack) << r.line;
  EXPECT_EQ(board.stores, 1) << "the old key is still there: there is nothing to put back";
  EXPECT_EQ(board.file, before);
}

TEST(TheStore, AStoreThatCannotPutTheOldKeyBackSaysSoAndNeverSaysItStoredOne) {
  const KeyPair fresh = keyPairFromSeed(18);
  FakeBoard board;
  board.boot(keyPairFromSeed(19));
  board.fail = FakeBoard::Fail::Truncate;
  board.failsLeft = 2;  // both writes fail: the new key and the old one put back
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r = mm::console::setPrivateKey(hexOf(fresh.prv, kPrvKeyBytes).c_str(), keep,
                                                    board.running.data());
  EXPECT_EQ(r.ending, KeySetEnding::Lost) << r.line;
  expectOneErrorLine(r);
  EXPECT_NE(std::string(r.line).find("could not be"), std::string::npos) << r.line;
  EXPECT_EQ(board.stores, 2);
}

TEST(TheStore, ABoardWithNoIdentityAtAllHasNoneToLose) {
  const KeyPair fresh = keyPairFromSeed(20);
  FakeBoard board;  // no file, nothing running
  board.fail = FakeBoard::Fail::Truncate;
  board.failsLeft = 1;
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r =
      mm::console::setPrivateKey(hexOf(fresh.prv, kPrvKeyBytes).c_str(), keep, nullptr);
  EXPECT_EQ(r.ending, KeySetEnding::PutBack) << r.line;
  expectOneErrorLine(r);
  EXPECT_NE(std::string(r.line).find("no identity to lose"), std::string::npos) << r.line;
}

TEST(TheStore, TheKeyIsReadBackAndComparedAndNotTakenOnTheStoresWord) {
  // The whole reason for the read-back: MeshCore's save says true for a file that opened, so a
  // store that says yes and keeps nothing must not be answered `ok`.
  const KeyPair fresh = keyPairFromSeed(21);
  FakeBoard board;
  board.boot(keyPairFromSeed(22));
  board.fail = FakeBoard::Fail::Half;
  board.failsLeft = 1;
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r = mm::console::setPrivateKey(hexOf(fresh.prv, kPrvKeyBytes).c_str(), keep,
                                                    board.running.data());
  EXPECT_FALSE(r.stored()) << r.line;
  EXPECT_EQ(std::string(r.line).find("ok:"), std::string::npos) << r.line;
}

// ================================================================ used from the next restart (4)

TEST(TheNextRestart, TheHeartbeatsPublicKeyIsTheOldOneUntilARestartAndTheNewOneAfterIt) {
  const KeyPair was = keyPairFromSeed(23);
  const KeyPair fresh = keyPairFromSeed(24);
  FakeBoard board;
  board.boot(was);
  const std::string wasRunning = board.runningPublicHex();
  ASSERT_EQ(wasRunning, hexOf(was.pub, kPubKeyBytes));
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r = mm::console::setPrivateKey(hexOf(fresh.prv, kPrvKeyBytes).c_str(), keep,
                                                    board.running.data());
  ASSERT_EQ(r.ending, KeySetEnding::Stored) << r.line;

  // The mesh, the observer's sign-in and the heartbeat are all on what is running, and that has
  // not moved: the file has.
  EXPECT_EQ(board.runningPublicHex(), wasRunning);
  EXPECT_EQ(board.running, std::vector<uint8_t>(was.prv, was.prv + kPrvKeyBytes));
  EXPECT_EQ(board.file, std::vector<uint8_t>(fresh.prv, fresh.prv + kPrvKeyBytes));

  board.restart();
  EXPECT_EQ(board.runningPublicHex(), hexOf(fresh.pub, kPubKeyBytes));
}

TEST(TheNextRestart, TheAnswerNamesTheNewIdentityAndSaysToRebootForIt) {
  const KeyPair fresh = keyPairFromSeed(25);
  FakeBoard board;
  board.boot(keyPairFromSeed(26));
  const IdentityKeep keep = keepOver(board);

  const KeySetResult r = mm::console::setPrivateKey(hexOf(fresh.prv, kPrvKeyBytes).c_str(), keep,
                                                    board.running.data());
  ASSERT_EQ(r.ending, KeySetEnding::Stored) << r.line;
  const std::string expected =
      "ok: identity " + hexOf(fresh.pub, kPubKeyBytes).substr(0, mm::console::kShortKeyHexLen) +
      ", reboot to use it";
  EXPECT_EQ(std::string(r.line), expected);
  // And not one byte of the private key is in the line.
  EXPECT_EQ(std::string(r.line).find(hexOf(fresh.prv, kPrvKeyBytes).substr(0, 8)),
            std::string::npos);
}

// ================================================================ it is not a setting (5)

TEST(NotASetting, TheKeyIsNoRowOfTheKeyTable) {
  EXPECT_EQ(mm::findKey("prv.key"), nullptr);
  EXPECT_EQ(mm::findKey("prvkey"), nullptr);
  for (int i = 0; i < mm::kKeyCount; i++) {
    EXPECT_EQ(std::string(mm::kKeys[i].name).find("prv"), std::string::npos) << mm::kKeys[i].name;
  }
}

TEST(NotASetting, GetWithNoKeyDoesNotPrintIt) {
  // `get` with no key is `describeEverySetting` over the table, which has no row for it: the one
  // function the cable and the server both read (task p1.31-88).
  struct Sink final : mm::TextOut {
    std::string text;
    void write(const char* s, size_t n) override { text.append(s, n); }
  } sink;
  mm::describeEverySetting(sink, nullptr,
                           [](void*, const mm::KeyDef&, char* value, size_t cap) -> size_t {
                             if (cap > 0) value[0] = '\0';
                             return 0;
                           });
  ASSERT_FALSE(sink.text.empty());
  EXPECT_EQ(sink.text.find("prv.key"), std::string::npos);
  EXPECT_EQ(sink.text.find("prvkey"), std::string::npos);
}

TEST(NotASetting, TheSettingsReportDoesNotCarryIt) {
  ASSERT_GT(mm::reportedKeyCount(), 0);
  for (int i = 0; i < mm::reportedKeyCount(); i++) {
    const mm::KeyDef* key = mm::reportedKeyAt(i);
    ASSERT_NE(key, nullptr);
    EXPECT_EQ(std::string(key->name).find("prv"), std::string::npos) << key->name;
  }
}

TEST(NotASetting, AnAskFromTheServerIsRefusedBecauseItIsNotOnTheList) {
  // Task 88's list is the one table an ask is matched against, and the key is not in it - so
  // `get prv.key` from MeshMaster is answered with that task's one `error:` line and nothing runs.
  EXPECT_EQ(mm::console::rowOf("get prv.key"), -1);
  EXPECT_EQ(mm::console::rowOf("get prvkey"), -1);
  EXPECT_EQ(mm::console::rowOf("set prv.key 00"), -1);
  for (int i = 0; i < mm::console::kRowCount; i++) {
    EXPECT_EQ(std::string(mm::console::kAnswered[i]).find("prv"), std::string::npos)
        << mm::console::kAnswered[i];
  }
}

TEST(NotASetting, EraseConfirmForgetsTheSettingsAndLeavesTheIdentity) {
  const mm::ParseResult r = mm::parseLine("erase confirm");
  ASSERT_TRUE(r.ok) << r.error;
  EXPECT_EQ(r.command.verb, mm::Verb::Erase);

  // And what `erase confirm` runs is the settings store and the handler beside it, neither of which
  // names the identity store: the key is on the file system and `eraseAll` is NVS.
  const std::string console = readFile(fs::path(PROJECT_DIR) / "src/console/Console.cpp");
  const size_t erase = console.find("case Verb::Erase:");
  ASSERT_NE(erase, std::string::npos);
  const std::string branch = console.substr(erase, console.find("case Verb::Note:", erase) - erase);
  EXPECT_EQ(branch.find("identity_store"), std::string::npos) << branch;
  EXPECT_EQ(branch.find("prv"), std::string::npos) << branch;
  EXPECT_NE(branch.find("the identity stays"), std::string::npos) << branch;

  const std::string main = readFile(fs::path(PROJECT_DIR) / "src/main.cpp");
  const size_t erased = main.find("void onErased() {");
  ASSERT_NE(erased, std::string::npos);
  const std::string body = main.substr(erased, main.find("\n}", erased) - erased);
  EXPECT_EQ(body.find("identity_store"), std::string::npos) << body;
  EXPECT_EQ(body.find("stored_identity_short"), std::string::npos) << body;
}

TEST(NotASetting, HelpNamesTheTwoCommands) {
  const std::string console = readFile(fs::path(PROJECT_DIR) / "src/console/Console.cpp");
  const size_t help = console.find("void Console::help() {");
  ASSERT_NE(help, std::string::npos);
  const std::string body =
      console.substr(help, console.find("void Console::presets()", help) - help);
  EXPECT_NE(body.find("get prv.key"), std::string::npos);
  EXPECT_NE(body.find("set prv.key <hex>"), std::string::npos);
}

// ================================================================ the echo, as a secret's (2)

TEST(TheEcho, TheTypedKeyIsEchoedAsAsterisks) {
  struct Case {
    const char* line;
    bool secret;
  };
  const Case cases[] = {
      {"set prv.key A", true},
      {"set prvkey A", true},
      {"set prv.key ", true},
      {"set prv.key", false},  // the key itself is still being typed
      {"set prv.ke", false},
      {"get prv.key", false},  // nothing is typed after `get`, so there is nothing to hide
      {"set wifi.pass hunter2", true},
      {"set wifi.pwd hunter2", true},
      {"set meshmaster.token mma_x", true},
      {"set radio.tx 20", false},
      {"", false},
  };
  for (const Case& c : cases) {
    EXPECT_EQ(mm::secretValueIsBeingTyped(c.line, std::strlen(c.line)), c.secret) << c.line;
  }
  EXPECT_FALSE(mm::secretValueIsBeingTyped(nullptr, 0));

  // And that is the one thing the console echoes a character by: the same function, over the line
  // as it stands.
  const std::string console = readFile(fs::path(PROJECT_DIR) / "src/console/Console.cpp");
  EXPECT_NE(console.find("secretValueIsBeingTyped() ? '*' : c"), std::string::npos);
  EXPECT_NE(console.find("return mm::secretValueIsBeingTyped(line_, len_);"), std::string::npos);
}

TEST(TheEcho, TheTypedLineIsForgottenAfterEveryCommand) {
  const std::string console = readFile(fs::path(PROJECT_DIR) / "src/console/Console.cpp");
  const size_t ran = console.find("    runLine();");
  ASSERT_NE(ran, std::string::npos);
  const size_t wiped = console.find("mm::wipeBytes(line_, sizeof line_);", ran);
  ASSERT_NE(wiped, std::string::npos) << "the line the key was typed on is not wiped";
  EXPECT_LT(wiped - ran, 400u);

  // And the parser's own copy of it, and the copy it handed the board.
  const std::string parser = readFile(fs::path(PROJECT_DIR) / "src/console/Parser.cpp");
  EXPECT_NE(parser.find("wipeBytes(buf, sizeof buf);"), std::string::npos);
  EXPECT_NE(console.find("mm::wipeBytes(r.command.value, sizeof r.command.value);"),
            std::string::npos);
}

// ================================================================ the rail (6)

namespace {

// The names a file the key's bytes pass through may not hold: the log, the 4 kB ring, the display
// and anything that posts to the server. Split, so this file does not contain what it forbids.
std::vector<std::string> forbiddenInKeyPath() {
  return {
      std::string("LOG") + "_I(",
      std::string("LOG") + "_W(",
      std::string("LOG") + "_E(",
      std::string("LOG") + "_D(",
      std::string("mm::log") + "f(",
      std::string("log") + "Ring(",
      std::string("console") + "Followed",
      std::string("console") + "Asked",
      std::string("post") + "ConsoleResult",
      std::string("Agent") + "Client::",
      std::string("agent") + ".",
      std::string("observer") + ".",
      std::string("oled") + ".",
      std::string("display") + ".",
      std::string("Serial") + "Log",
  };
}

// Every hit of the list in `text`, as "where:line: pattern".
std::vector<std::string> keyPathHits(const std::string& text, const char* where) {
  std::vector<std::string> hits;
  size_t from = 0;
  int line = 1;
  while (from <= text.size()) {
    size_t eol = text.find('\n', from);
    if (eol == std::string::npos) eol = text.size();
    const std::string one = text.substr(from, eol - from);
    for (const std::string& pat : forbiddenInKeyPath()) {
      if (one.find(pat) != std::string::npos) {
        hits.push_back(std::string(where) + ":" + std::to_string(line) + ": " + pat);
      }
    }
    if (eol == text.size()) break;
    from = eol + 1;
    line++;
  }
  return hits;
}

std::string joined(const std::vector<std::string>& hits) {
  std::string all;
  for (const std::string& h : hits) all += "  " + h + "\n";
  return all;
}

}  // namespace

TEST(TheRail, NoFileTheKeysBytesPassThroughNamesTheLogTheRingOrTheUplink) {
  std::vector<std::string> hits;
  for (const char* rel : {"src/console/PrivateKey.h", "src/console/PrivateKey.cpp"}) {
    const std::vector<std::string> one = keyPathHits(readFile(fs::path(PROJECT_DIR) / rel), rel);
    hits.insert(hits.end(), one.begin(), one.end());
  }

  // And the board's half: the block of main.cpp between the two sentinels, which is the whole of
  // what the key passes through there.
  const std::string main = readFile(fs::path(PROJECT_DIR) / "src/main.cpp");
  const size_t open = main.find("// ---- the private key over USB, and nowhere else (task p1.31-90)");
  ASSERT_NE(open, std::string::npos) << "the sentinel the rail reads between is gone from main.cpp";
  const size_t close = main.find("// ---- end of the private key over USB", open);
  ASSERT_NE(close, std::string::npos) << "the closing sentinel is gone from main.cpp";
  const std::string block = main.substr(open, close - open);
  EXPECT_GT(block.size(), 800u) << "the block the rail reads has shrunk to nothing";
  const std::vector<std::string> blockHits = keyPathHits(block, "src/main.cpp (the key's block)");
  hits.insert(hits.end(), blockHits.begin(), blockHits.end());

  EXPECT_TRUE(hits.empty()) << "a file the private key passes through names the log, the ring or "
                               "the uplink:\n"
                            << joined(hits);
}

TEST(TheRail, TheRailFailsOnAPlantedLogCall) {
  // The rail is only worth having if it bites: three lines that would put a key where it must never
  // be, each caught by the list above.
  const std::string planted = std::string("void printPrivateKey(Stream& out) {\n") + "  " + "LOG" +
                              "_I(\"key %s\", hex);\n" + "  " + "console" + "Followed.note(hex);\n" +
                              "  " + "agent" + ".postWhatWaits();\n" + "}\n";
  const std::vector<std::string> hits = keyPathHits(planted, "planted");
  EXPECT_GE(hits.size(), 3u) << joined(hits);
}

TEST(TheRail, TheBuffersTheHexPassesThroughAreWipedWhenTheReplyIsWritten) {
  const std::string main = readFile(fs::path(PROJECT_DIR) / "src/main.cpp");
  const size_t fn = main.find("void printPrivateKey(Stream& out) {");
  ASSERT_NE(fn, std::string::npos);
  const std::string body = main.substr(fn, main.find("\n}", fn) - fn);
  EXPECT_NE(body.find("out.flush();"), std::string::npos);
  EXPECT_NE(body.find("mm::wipeBytes(prv, sizeof prv);"), std::string::npos);
  EXPECT_NE(body.find("mm::wipeBytes(hex, sizeof hex);"), std::string::npos);
  EXPECT_LT(body.find("out.flush();"), body.find("mm::wipeBytes(prv, sizeof prv);"));

  const size_t take = main.find("void takePrivateKey(const char* hex, Stream& out) {");
  ASSERT_NE(take, std::string::npos);
  const std::string taken = main.substr(take, main.find("\n}", take) - take);
  EXPECT_NE(taken.find("mm::wipeBytes(old, sizeof old);"), std::string::npos);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
