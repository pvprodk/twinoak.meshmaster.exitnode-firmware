// The broker connection's state machine (tasks/phase-1.7/27), driven on a host with a fake
// client and a clock the test moves: connect and publish, a refused sign-in and its backoff, the
// clock missing, the heap short, the uplink's memory failure taking the highest slot down, a lost
// connection and the reconnect, the token's renewal before it expires, the queue's bound, the
// chain that ends elsewhere, WiFi going away, a setting changed under a live slot - and a read of
// the log ring after all of it, which must hold counts and reasons and never a token, a password
// or a payload.
//
// Since task p1.32-94 it also drives **the board's turn at a handshake**
// (src/platform/Handshakes.h): two slots and an uplink over a thousand random steps with no two
// handshakes overlapping, a call that waits the fifteen-second bound and then goes, the gate
// asking for what a slot's handshake was measured taking, a V3 that holds one slot and says so,
// and a board with PSRAM that waits for nothing it did not wait for before. Task p1.31-95 made
// the rule **every** call of the uplink's and not only one that opens a connection, so the
// thousand steps now hold that no call of any kind overlaps a slot's handshake, a call over the
// kept connection waits on a board that takes turns and not on one with PSRAM, and a slot that
// asks while a call is in flight and a call that asks while a slot handshakes both end.
//
// Nothing here opens a socket: the client is `FakeClient` below, the heap two numbers, the clock
// two counters, and the uplink `FakeUplink` - src/agent/KeepAlive.h's policy over a transport
// that opens nothing. The signer is MeshCore's ed25519 with a fixed seed (as test_observer's), so the
// tokens handed to the fake are real tokens and the renewal test can see them change.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include <ed_25519.h>

#include <agent/Log.h>
#include <agent/LogRing.h>

#include "observer/Advert.h"
#include "observer/Config.h"
#include "observer/Connection.h"
#include "observer/Dialect.h"
#include "observer/Token.h"
#include "agent/KeepAlive.h"
#include "platform/Handshakes.h"

using namespace mm::observer;

namespace {

// ---- the board, as two counters and two numbers ---------------------------------------------

uint32_t g_millis = 1000;
uint32_t g_epoch = 1793016000;  // 2026-10-26T12:00:00Z
uint32_t g_free = 200 * 1024;
uint32_t g_largest = 100 * 1024;
uint32_t g_psramFree = 1500 * 1024;  // a V4's 2 MB less what the core keeps; a V3 reads 0 (main.cpp, ESP.getFreePsram)
uint32_t g_psramLargest = 1024 * 1024;

uint32_t fakeMillis() { return g_millis; }
uint32_t fakeEpoch() { return g_epoch; }
uint32_t fakeFree() { return g_free; }
uint32_t fakeLargest() { return g_largest; }
uint32_t fakePsramFree() { return g_psramFree; }
uint32_t fakePsramLargest() { return g_psramLargest; }
uint32_t fakeRandom() { return 0; }  // withJitter(ms, 0) is ms less a quarter: the earliest the step allows

void advance(uint32_t ms) {
  g_millis += ms;
  if (g_epoch != 0) g_epoch += ms / 1000;
}

// 5 s with random 0 is 3 750 ms; the view's waitMs says the same.
uint32_t jittered(uint32_t ms) { return ms - ms * 25 / 100; }

// ---- the fake client ----------------------------------------------------------------------------

struct Opened {
  std::string uri, username, password, willTopic, willPayload;
  bool willRetain = false;
  bool bundle = false;  // caPem was nullptr: the core's bundle
  uint16_t keepalive = 0;
};

struct Published {
  std::string topic, payload;
  uint8_t qos = 0;
  bool retain = false;
};

struct Event {
  ClientEvent event;
  ErrorKind kind;
  std::string reason;
};

class FakeClient : public Client {
 public:
  std::vector<Opened> opens;
  std::vector<Published> published;
  std::deque<Event> events;
  int closes = 0;
  bool isOpen = false;
  bool acceptPublish = true;
  size_t outbox = 0;
  bool failOpen = false;
  std::string failReason;
  // The board's turn and this slot's own handshake (task p1.32-94), as src/net/MqttClient.cpp
  // holds them: the turn is taken inside open() and let go when **this client** says the
  // handshake ended - which here is when the test queues the event that ends it, and on a board
  // is esp-mqtt's own task. `handshake` is what the test says that handshake cost.
  mm::platform::HandshakeTurn* turn = nullptr;
  int slot = 0;
  HandshakeCost handshake;
  bool handshaking = false;

  bool open(const ClientConfig& cfg, char* reason, size_t cap) override {
    if (failOpen) {
      std::snprintf(reason, cap, "%s", failReason.c_str());
      return false;
    }
    handshaking = true;
    if (turn != nullptr) turn->slotBegan(slot);
    Opened o;
    o.uri = cfg.uri;
    o.username = cfg.username != nullptr ? cfg.username : "";
    o.password = cfg.password != nullptr ? cfg.password : "";
    o.willTopic = cfg.willTopic != nullptr ? cfg.willTopic : "";
    o.willPayload = cfg.willPayload != nullptr ? std::string(cfg.willPayload, cfg.willLen) : "";
    o.willRetain = cfg.willRetain;
    o.bundle = cfg.caPem == nullptr;
    o.keepalive = cfg.keepaliveS;
    opens.push_back(o);
    isOpen = true;
    return true;
  }
  void close() override {
    if (isOpen) closes++;
    isOpen = false;
    events.clear();
    endHandshake();
  }
  bool publish(const char* topic, const char* payload, size_t len, uint8_t qos, bool retain) override {
    if (!isOpen || !acceptPublish) return false;
    published.push_back({topic, std::string(payload, len), qos, retain});
    return true;
  }
  ClientEvent takeEvent(ErrorKind& kind, char* reason, size_t cap) override {
    if (events.empty()) {
      kind = ErrorKind::Other;
      reason[0] = '\0';
      return ClientEvent::None;
    }
    const Event e = events.front();
    events.pop_front();
    kind = e.kind;
    std::snprintf(reason, cap, "%s", e.reason.c_str());
    return e.event;
  }
  size_t outboxBytes() override { return outbox; }
  bool lastHandshake(HandshakeCost& out) override {
    out = handshake;
    return handshake.any;
  }

  // The handshake has ended, on this client's own side of the seam: the turn goes back and the
  // figures the test gave stand. Idempotent, as the board's is.
  void endHandshake() {
    handshaking = false;
    if (turn != nullptr) turn->slotEnded(slot);
  }

  // What the broker does, as the test says it:
  void accept() {
    endHandshake();
    events.push_back({ClientEvent::Connected, ErrorKind::Other, ""});
  }
  void refuse(const char* why) {
    endHandshake();
    events.push_back({ClientEvent::Refused, ErrorKind::Other, why});
  }
  void fail(ErrorKind kind, const char* why) {
    endHandshake();
    events.push_back({ClientEvent::Error, kind, why});
  }
  void drop() {
    endHandshake();
    events.push_back({ClientEvent::Disconnected, ErrorKind::Other, ""});
  }
  const Opened& lastOpen() const { return opens.back(); }
  int statusPublished() const {
    int n = 0;
    for (const Published& p : published) {
      if (p.topic.find("/status") != std::string::npos) n++;
    }
    return n;
  }
  int packetsPublished() const {
    int n = 0;
    for (const Published& p : published) {
      if (p.topic.find("/packets") != std::string::npos) n++;
    }
    return n;
  }
  // The node's own advert (task p1.24-76): a packet message with direction `tx`, and the only
  // message of this firmware's that has one.
  int advertsPublished() const {
    int n = 0;
    for (const Published& p : published) {
      if (p.payload.find("\"direction\":\"tx\"") != std::string::npos) n++;
    }
    return n;
  }
  const Published* lastAdvert() const {
    for (size_t i = published.size(); i > 0; i--) {
      if (published[i - 1].payload.find("\"direction\":\"tx\"") != std::string::npos) return &published[i - 1];
    }
    return nullptr;
  }
};

// ---- the signer, the status, the log -----------------------------------------------------------

struct FixedIdentity : public Signer {
  uint8_t pub[32];
  uint8_t prv[64];
  FixedIdentity() {
    uint8_t seed[32];
    for (int i = 0; i < 32; i++) seed[i] = static_cast<uint8_t>(0x5A ^ (i * 7));
    ed25519_create_keypair(pub, prv, seed);
  }
  bool sign(const uint8_t* msg, size_t len, uint8_t sig[kSignatureSize]) override {
    ed25519_sign(sig, msg, len, pub, prv);
    return true;
  }
  std::string pubHex() const {
    char hex[65];
    hexUpper(pub, 32, hex, sizeof hex);
    return hex;
  }
};

// The status message a board would make: Dialect.h's formatStatus over fixed fields.
struct FixedStatus : public StatusSource {
  std::string originId;
  size_t formatStatus(const char* status, char* out, size_t cap) override {
    StatusFields f;
    f.status = status;
    f.origin = "MeshMaster-TEST";
    f.originId = originId.c_str();
    f.model = "Heltec V3";
    f.firmwareVersion = "v1.18.0-81dbae5";
    f.radio = "869.617981,62.5,8,8";
    f.clientVersion = "meshmaster-agent/0.7.10+542d862";
    f.atEpoch = g_epoch;
    f.uptimeSecs = static_cast<int>(g_millis / 1000);
    return mm::observer::formatStatus(f, out, cap);
  }
};

// The node's own advert, as the board makes it (task p1.24-76; src/observer/Observer.cpp's
// formatAdvert): a real advert of Advert.h, signed with the identity above, formatted as a
// packet message with direction `tx`. **No position, no advert** - and that is the default here,
// so every test written before this one drives a board whose messages are the ones it always
// sent, which is the whole of "with either key unset nothing changes".
struct FixedAdvert : public AdvertSource {
  Signer* signer = nullptr;
  const uint8_t* pubKey = nullptr;
  std::string originId;
  const char* origin = "MeshMaster-TEST";
  bool hasPosition = false;
  int32_t latMicro = 56162939;
  int32_t lonMicro = 10203921;
  int asked = 0;  // how often the connections asked for one: building one signs, so it matters

  size_t formatAdvert(char* out, size_t cap) override {
    asked++;
    if (!hasPosition || signer == nullptr || pubKey == nullptr) return 0;
    AdvertFields a;
    a.publicKey = pubKey;
    a.name = origin;
    a.latMicro = latMicro;
    a.lonMicro = lonMicro;
    a.atEpoch = g_epoch;
    uint8_t raw[kAdvertFrameCap];
    uint8_t hash[kHashSize];
    const size_t len = buildAdvert(a, *signer, raw, sizeof raw, hash);
    if (len == 0) return 0;
    PacketFields f;
    f.origin = origin;
    f.originId = originId.c_str();
    f.atEpoch = g_epoch;
    f.raw = raw;
    f.rawLen = len;
    f.hash = hash;
    f.direction = "tx";
    return formatPacket(f, out, cap);
  }
};

// Every line the connections report, through mm::logf as the board does (Observer::reportLine),
// into the ring `dump` prints and into a vector the assertions read.
std::vector<std::string> g_log;
void logSink(const char* line, size_t len) {
  g_log.emplace_back(line, len);
  mm::logRing().add(line, len);
}
void reportLine(void*, mm::LogLevel level, const char* line) { mm::logf(level, "%s", line); }

std::string logText() {
  std::string all;
  for (const std::string& l : g_log) all += l;
  return all;
}

// ---- the board's turn at a handshake (task p1.32-94) -----------------------------------------
//
// `fakeRest` is the seam src/platform/Handshakes.h waits through. On a board it is the core's
// `delay`, which lets esp-mqtt's task run; here it moves the clock and, after `g_handshakeLooks`
// looks, lets the slot that holds the turn finish - which is a handshake that takes exactly that
// long. Set the number beyond what fifteen seconds of looks can reach and the slot's handshake
// never ends, which is the case the bound exists for.
//
// The three globals point into the rig that was built last. Only the tests of this section wait
// through the seam, and each of them builds one rig.
class FakeClient;
mm::platform::HandshakeTurn* g_turn = nullptr;
FakeClient* g_turnClients = nullptr;
int g_handshakeLooks = 1;
int g_restSeenSlot = -1;
int g_looksLeft = 0;
// An observer pass run from inside the rest (task p1.31-95). On a board the loop task is the one
// that waits *and* the one that asks for a slot, so "a slot asks while a call is in flight" is a
// moment that exists only inside the wait - this is the seam that makes it exist here. nullptr,
// which is every test but the one, leaves the rest exactly as task 94 wrote it.
Connections* g_restPass = nullptr;

void fakeRest(uint32_t ms);

// ---- the rig ---------------------------------------------------------------------------------------

const char* const kIata = "AAR";
const char* const kOwner = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
const char* const kEmail = "owner@example.dk";

// The board under test is a profile (observer/Board.h): the V4's by default, so that the tests
// of pile 1.7 - two slots and PSRAM - run as written; a test of the V3's internal-only gate says
// so (Rig(kHeltecV3)), and one of a board with a single slot brings a profile of its own.
struct Rig {
  FakeClient client[kSlots];
  FixedIdentity identity;
  FixedStatus status;
  FixedAdvert advert;
  Connections link;
  ObserverSettings settings;
  std::string pubHex;
  // One handshake at a time (task p1.32-94), wired exactly as src/main.cpp wires it: every slot's
  // client takes the turn and the connections ask it, and the board's own answer to whether it
  // needs to at all lives inside `begin()` - a board with PSRAM takes no turns and nothing of it
  // waits for anything it did not wait for before.
  mm::platform::HandshakeTurn turn;

  explicit Rig(const BoardProfile& board = kHeltecV4) {
    g_millis = 1000;
    g_epoch = 1793016000;
    g_free = 200 * 1024;
    g_largest = 100 * 1024;
    g_psramFree = board.psram ? 1500 * 1024 : 0;
    g_psramLargest = board.psram ? 1024 * 1024 : 0;
    g_log.clear();
    mm::logRing().clear();
    mm::logBegin(&fakeEpoch, &fakeMillis);
    mm::logSetLevel(mm::LogLevel::Debug);
    mm::logSetSink(&logSink);

    pubHex = identity.pubHex();
    status.originId = pubHex;
    advert.originId = pubHex;
    advert.signer = &identity;
    advert.pubKey = identity.pub;
    Client* const clients[kSlots] = {&client[0], &client[1]};
    Environment env;
    env.millis = &fakeMillis;
    env.epoch = &fakeEpoch;
    env.freeHeap = &fakeFree;
    env.largestBlock = &fakeLargest;
    env.freePsram = &fakePsramFree;
    env.largestPsram = &fakePsramLargest;
    env.random = &fakeRandom;
    env.caPem = "-----BEGIN CERTIFICATE-----\nTEST\n-----END CERTIFICATE-----\n";
    env.board = &board;
    turn.begin(!board.psram, &fakeMillis, &fakeRest);
    for (int i = 0; i < kSlots; i++) {
      client[i].slot = i;
      client[i].turn = &turn;
    }
    env.handshakes = &turn;
    g_turn = &turn;
    g_turnClients = client;
    g_handshakeLooks = 1;
    g_restSeenSlot = -1;
    g_looksLeft = 0;
    g_restPass = nullptr;
    link.begin(clients, env, identity, status, &reportLine, nullptr);
    link.setAdvertSource(&advert);

    settings.iata = kIata;
    settings.owner = kOwner;
    settings.email = kEmail;
    settings.origin = "MeshMaster-TEST";
    settings.slot[0].preset = "meshview";
    settings.slot[1].preset = "none";
  }

  void configure() { link.configure(settings, observerEnabled(settings, nullptr, 0), pubHex.c_str(), "meshmaster-agent/test"); }

  // Loop once, then move the clock.
  void tick(uint32_t ms = 0) {
    link.loop();
    if (ms > 0) advance(ms);
  }

  SlotState state(int i) const { return link.view(i).state; }

  // The usual start: slot 1 configured, WiFi up, one pass - the slot is connecting.
  void startSlot1() {
    configure();
    link.setLinkUp(true);
    tick();
    ASSERT_EQ(SlotState::Connecting, state(0));
  }
  // ...and the broker accepts: connected, status published.
  void connectSlot1() {
    startSlot1();
    client[0].accept();
    tick();
    ASSERT_EQ(SlotState::Connected, state(0));
  }

  // What this slot's client says its last handshake cost, as the board's client measures it
  // (observer::HandshakeCost; src/net/MqttClient.cpp).
  void measureHandshake(int slot, uint32_t freeBefore, uint32_t lowest) {
    client[slot].handshake.any = true;
    client[slot].handshake.freeBefore = freeBefore;
    client[slot].handshake.lowest = lowest;
    client[slot].handshake.atMillis = g_millis;
  }

  std::string packetMessage(int n = 0) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "{\"type\":\"PACKET\",\"n\":\"%d\",\"raw\":\"DEADBEEF%04X\"}", n, n);
    return buf;
  }
};

void fakeRest(uint32_t ms) {
  advance(ms);
  if (g_turn == nullptr) return;
  const int slot = g_turn->slotHandshaking();
  if (slot < 0) {
    g_restSeenSlot = -1;
    return;
  }
  if (slot != g_restSeenSlot) {
    g_restSeenSlot = slot;
    g_looksLeft = g_handshakeLooks;
  }
  if (g_looksLeft > 0 && --g_looksLeft == 0 && g_turnClients != nullptr) {
    g_turnClients[slot].accept();  // the broker answered: the handshake is over
    g_restSeenSlot = -1;
    if (g_restPass != nullptr) g_restPass->loop();  // ...and the observer asks, inside the call
  }
}

// The uplink, as this suite sees it: src/agent/KeepAlive.h's policy over a transport that opens
// nothing. `exchange` is where a handshake of the uplink's actually happens, so it is where the
// test asks whether a slot is in one at the same time.
struct FakeUplink : public mm::uplink::Transport {
  mm::uplink::KeepAlive line;
  bool alive = false;        // whether the client still sees a kept connection
  bool answer = true;        // whether the exchange is answered
  int callsSeen = 0;         // exchanges made, of either kind
  int handshakesSeen = 0;    // ...of which, those that began on a new connection
  // Calls made with a slot in its own handshake at the same moment. **Every** call is counted
  // here since task p1.31-95, not only the ones that make a handshake of their own: a call over
  // the kept connection takes heap while it runs too, and the whole of that task is that it no
  // longer runs inside a slot's handshake either.
  int overlaps = 0;
  uint32_t longestWaitMs = 0;

  bool connected() override { return alive; }
  void close() override { alive = false; }
  mm::uplink::Attempt exchange(mm::uplink::Root) override {
    mm::uplink::Attempt a;
    callsSeen++;
    if (line.lastHandshook()) handshakesSeen++;
    if (g_turn != nullptr && g_turn->slotHandshaking() >= 0) overlaps++;
    a.code = answer ? 200 : 0;
    alive = answer;
    return a;
  }
  void call(mm::platform::HandshakeTurn& turn) {
    const uint32_t before = turn.stats().uplinkWaitedMs;
    line.takeTurnsWith(&turn);
    line.call(*this, mm::uplink::Root::IsrgRootX1, g_epoch);
    const uint32_t waited = turn.stats().uplinkWaitedMs - before;
    if (waited > longestWaitMs) longestWaitMs = waited;
  }
};

}  // namespace

// ---- connect and publish -----------------------------------------------------------------------

TEST(Connect, ASlotWaitsForWifiThenOpensWithTheTokenTheRootsAndTheWill) {
  Rig r;
  r.configure();
  EXPECT_EQ(SlotState::WaitingForLink, r.state(0));
  EXPECT_EQ(SlotState::Off, r.state(1));
  r.tick();
  EXPECT_EQ(SlotState::WaitingForLink, r.state(0)) << "no wifi, nothing tried";
  EXPECT_EQ(0u, r.client[0].opens.size());

  r.link.setLinkUp(true);
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(0));
  ASSERT_EQ(1u, r.client[0].opens.size());
  const Opened& o = r.client[0].lastOpen();
  EXPECT_EQ("wss://mqtt.meshview.dk:443/mqtt", o.uri);
  EXPECT_EQ("v1_" + r.pubHex, o.username);
  EXPECT_FALSE(o.bundle) << "the carried roots first";
  EXPECT_EQ(kKeepaliveS, o.keepalive);
  // The password is the token: three base64url/hex parts, the claims naming the audience.
  EXPECT_EQ(2, static_cast<int>(std::count(o.password.begin(), o.password.end(), '.')));
  EXPECT_EQ(std::string::npos, o.password.find(' '));
  // The will: a retained-where-allowed "offline" status on the status topic. meshview takes no retain.
  EXPECT_EQ("meshcore/AAR/" + r.pubHex + "/status", o.willTopic);
  EXPECT_EQ(0u, o.willPayload.find("{\"status\":\"offline\""));
  EXPECT_FALSE(o.willRetain);

  r.client[0].accept();
  r.tick();
  EXPECT_EQ(SlotState::Connected, r.state(0));
  EXPECT_EQ(1u, r.link.view(0).stats.connects);
  ASSERT_EQ(1, r.client[0].statusPublished()) << "a status at connect";
  EXPECT_EQ(1, r.client[0].published[0].qos);
  EXPECT_FALSE(r.client[0].published[0].retain) << "meshview is a custom slot's settings: no retain";
  EXPECT_EQ(0u, r.client[0].published[0].payload.find("{\"status\":\"online\""));
  EXPECT_EQ(1, r.link.connectedSlots());
  EXPECT_EQ(1, r.link.configuredSlots());
}

TEST(Connect, MeshmapperRetainsItsStatusAndItsWill) {
  Rig r;
  r.settings.slot[0].preset = "meshmapper";
  r.connectSlot1();
  EXPECT_TRUE(r.client[0].lastOpen().willRetain);
  EXPECT_EQ("wss://mqtt.meshmapper.net:443/mqtt", r.client[0].lastOpen().uri);
  ASSERT_EQ(1, r.client[0].statusPublished());
  EXPECT_TRUE(r.client[0].published[0].retain);
}

TEST(Publish, EveryPacketMessageGoesToThePacketsTopicQosZeroAndIsCounted) {
  Rig r;
  r.connectSlot1();
  const std::string m = r.packetMessage(1);
  r.link.onPacketMessage(m.c_str(), m.size());
  r.tick();
  ASSERT_EQ(1, r.client[0].packetsPublished());
  const Published& p = r.client[0].published.back();
  EXPECT_EQ("meshcore/AAR/" + r.pubHex + "/packets", p.topic);
  EXPECT_EQ(m, p.payload);
  EXPECT_EQ(0, p.qos);
  EXPECT_FALSE(p.retain);
  EXPECT_EQ(2u, r.link.view(0).stats.published) << "the status and the packet";
  EXPECT_EQ(0u, r.link.view(0).stats.dropped);
}

TEST(Publish, TheStatusIsRepeatedEveryFiveMinutes) {
  Rig r;
  r.connectSlot1();
  EXPECT_EQ(1, r.client[0].statusPublished());
  r.tick(kStatusIntervalMs - 1000);
  r.tick();
  EXPECT_EQ(1, r.client[0].statusPublished()) << "not yet";
  r.tick(1000);
  r.tick();
  EXPECT_EQ(2, r.client[0].statusPublished());
}

TEST(Publish, TheQueueIsBoundedInBytesOldestDroppedAndCounted) {
  Rig r;
  r.connectSlot1();
  r.client[0].acceptPublish = false;  // the client takes nothing: everything queues
  std::string m[6];
  for (int i = 0; i < 6; i++) {
    m[i] = r.packetMessage(i);
    m[i].resize(600, 'x');  // 600 bytes each: three fit in kQueueBytes, the fourth evicts the first
    r.link.onPacketMessage(m[i].c_str(), m[i].size());
  }
  SlotView v = r.link.view(0);
  EXPECT_EQ(3u * 602u, v.queued);
  EXPECT_EQ(3u, v.stats.dropped);
  r.client[0].acceptPublish = true;
  r.tick();
  ASSERT_EQ(3, r.client[0].packetsPublished());
  EXPECT_EQ(m[3], r.client[0].published[1].payload) << "the oldest kept goes first";
  EXPECT_EQ(m[5], r.client[0].published[3].payload);
  EXPECT_EQ(0u, r.link.view(0).queued);
}

TEST(Publish, AFullOutboxHoldsTheQueueAndASlotNotConnectedDrops) {
  Rig r;
  r.connectSlot1();
  r.client[0].outbox = kOutboxBytes;  // the client's own outbox is full
  const std::string m = r.packetMessage(7);
  r.link.onPacketMessage(m.c_str(), m.size());
  r.tick();
  EXPECT_EQ(0, r.client[0].packetsPublished());
  EXPECT_EQ(m.size() + 2, r.link.view(0).queued);
  r.client[0].outbox = 0;
  r.tick();
  EXPECT_EQ(1, r.client[0].packetsPublished());

  // Down: a message is dropped at once, not kept for later.
  r.client[0].drop();
  r.tick();
  ASSERT_EQ(SlotState::BackingOff, r.state(0));
  r.link.onPacketMessage(m.c_str(), m.size());
  EXPECT_EQ(1u, r.link.view(0).stats.dropped);
  EXPECT_EQ(0u, r.link.view(0).queued);
}

// ---- refused, lost, backing off -----------------------------------------------------------------

TEST(Refused, ASignInRefusedBacksOffFiveSecondsDoublingToTenMinutesWithTheReason) {
  Rig r;
  r.startSlot1();
  r.client[0].refuse("bad username or password (CONNACK 4)");
  r.tick();
  SlotView v = r.link.view(0);
  EXPECT_EQ(SlotState::BackingOff, v.state);
  EXPECT_EQ(1u, v.stats.refusals);
  EXPECT_EQ(jittered(5000), v.waitMs);
  EXPECT_STREQ("bad username or password (CONNACK 4)", v.lastError);
  EXPECT_EQ(1, r.client[0].closes);
  EXPECT_NE(std::string::npos, logText().find("sign-in refused: bad username or password (CONNACK 4)"));

  // The ladder: 5, 10, 20, 40 ... 600 s, each attempt a new open with a new token.
  uint32_t expected = 5000;
  for (int attempt = 2; attempt <= 12; attempt++) {
    r.tick(jittered(expected));
    r.tick();
    ASSERT_EQ(SlotState::Connecting, r.state(0)) << "attempt " << attempt;
    ASSERT_EQ(static_cast<size_t>(attempt), r.client[0].opens.size());
    r.client[0].refuse("not authorized (CONNACK 5)");
    r.tick();
    expected = expected * 2 > kMaxBackoffMs ? kMaxBackoffMs : expected * 2;
    EXPECT_EQ(jittered(expected), r.link.view(0).waitMs) << "attempt " << attempt;
  }
  EXPECT_EQ(jittered(kMaxBackoffMs), r.link.view(0).waitMs) << "ten minutes is the ceiling";
  EXPECT_EQ(12u, r.link.view(0).stats.refusals);
}

TEST(Lost, AConnectionLostReconnectsAfterTheBackoffAndAStableSessionClearsIt) {
  Rig r;
  r.connectSlot1();
  r.client[0].drop();
  r.tick();
  SlotView v = r.link.view(0);
  EXPECT_EQ(SlotState::BackingOff, v.state);
  EXPECT_EQ(1u, v.stats.errors);
  // The reason, and the heap at the failure (task p1.32-94, deliverable 5).
  EXPECT_STREQ("connection lost; heap 204800 free, largest block 102400", v.lastError);
  r.tick(jittered(5000));
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(0));
  r.client[0].accept();
  r.tick();
  EXPECT_EQ(SlotState::Connected, r.state(0));
  EXPECT_EQ(2u, r.link.view(0).stats.connects);
  EXPECT_EQ(2, r.client[0].statusPublished()) << "a status on every connect";

  // Dropped again at once: the step doubles (the session was not up for two minutes)...
  r.client[0].drop();
  r.tick();
  EXPECT_EQ(jittered(10000), r.link.view(0).waitMs);
  r.tick(jittered(10000));
  r.tick();
  r.client[0].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(0));
  // ...and after two minutes up it is forgotten: the next loss starts at 5 s again.
  r.tick(kStableMs);
  r.tick();
  r.client[0].drop();
  r.tick();
  EXPECT_EQ(jittered(5000), r.link.view(0).waitMs);
}

TEST(Lost, NoAnswerInSixtySecondsIsAFailure) {
  Rig r;
  r.startSlot1();
  r.tick(kConnectTimeoutMs + 1);
  r.tick();
  EXPECT_EQ(SlotState::BackingOff, r.state(0));
  EXPECT_STREQ("no answer from the broker in 60 s; heap 204800 free, largest block 102400", r.link.view(0).lastError);
}

// **A connect that fails says what the heap was** (task p1.32-94, deliverable 5): the two figures
// after the reason it already had, in the slot's `last error` - which the heartbeat carries, so
// MeshMaster's card shows the same words - and in the log line. A sign-in the broker *refused* is
// the broker's answer and not the board's memory, and carries no figures; and the one reason too
// long to carry them whole keeps its own words instead of losing their tail.
TEST(Handshakes, AConnectThatFailsSaysWhatTheHeapWas) {
  Rig r;
  r.connectSlot1();
  g_free = 39896;
  g_largest = 24564;  // Risskov, 16 December, a quarter of an hour after a start
  r.client[0].fail(ErrorKind::Other, "transport error (esp 0x0, tls -0x0000)");
  r.tick();
  ASSERT_EQ(SlotState::BackingOff, r.state(0));
  EXPECT_STREQ("transport error (esp 0x0, tls -0x0000); heap 39896 free, largest block 24564", r.link.view(0).lastError);
  EXPECT_NE(std::string::npos,
            logText().find("transport error (esp 0x0, tls -0x0000); heap 39896 free, largest block 24564; next attempt in"))
      << logText();
  EXPECT_LE(std::strlen(r.link.view(0).lastError), kLastErrorCap - 1) << "the server keeps 120 characters of it";

  // A refusal is the broker's answer: the reason it always had, and no figures.
  Rig b;
  b.startSlot1();
  b.client[0].refuse("bad username or password (CONNACK 4)");
  b.tick();
  EXPECT_STREQ("bad username or password (CONNACK 4)", b.link.view(0).lastError);

  // And the longest reason there is keeps its words whole.
  Rig c;
  c.settings.slot[0].preset = "custom";
  c.settings.slot[0].server = "wss://broker.example.net:443/mqtt";
  c.settings.slot[0].audience = "broker.example.net";
  c.startSlot1();
  c.client[0].fail(ErrorKind::ChainNotVerified, "the certificate chain did not verify (flags 0x8)");
  c.tick();
  ASSERT_EQ(SlotState::Connecting, c.state(0)) << "the core's bundle is tried once";
  c.client[0].fail(ErrorKind::ChainNotVerified, "the certificate chain did not verify (flags 0x8)");
  c.tick();
  EXPECT_STREQ("refused: the certificate chain ends at no root this firmware carries nor the core's bundle",
               c.link.view(0).lastError);
}

TEST(Lost, AClientThatCannotStartBacksOffWithItsReason) {
  Rig r;
  r.client[0].failOpen = true;
  r.client[0].failReason = "no memory for the client";
  r.configure();
  r.link.setLinkUp(true);
  r.tick();
  EXPECT_EQ(SlotState::BackingOff, r.state(0));
  EXPECT_STREQ("no memory for the client; heap 204800 free, largest block 102400", r.link.view(0).lastError);
  EXPECT_EQ(1u, r.link.view(0).stats.errors);
}

// ---- the clock -----------------------------------------------------------------------------------

TEST(Clock, NoClockNoTokenNoConnection) {
  Rig r;
  g_epoch = 0;
  r.configure();
  r.link.setLinkUp(true);
  r.tick();
  EXPECT_EQ(SlotState::WaitingForClock, r.state(0));
  EXPECT_EQ(0u, r.client[0].opens.size());
  r.tick(60000);
  r.tick();
  EXPECT_EQ(SlotState::WaitingForClock, r.state(0)) << "a minute later, still no clock, still nothing";
  g_epoch = 1793016000;
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));
  ASSERT_EQ(1u, r.client[0].opens.size());
  // The token was made with the clock that just arrived: its claims decode to that iat.
  const std::string token = r.client[0].lastOpen().password;
  const size_t dot1 = token.find('.');
  const size_t dot2 = token.find('.', dot1 + 1);
  const std::string claims64 = token.substr(dot1 + 1, dot2 - dot1 - 1);
  std::vector<uint8_t> claims(claims64.size());
  const size_t n = base64UrlDecode(claims64.c_str(), claims64.size(), claims.data(), claims.size());
  const std::string json(reinterpret_cast<const char*>(claims.data()), n);
  EXPECT_NE(std::string::npos, json.find("\"iat\":1793016000"));
  EXPECT_NE(std::string::npos, json.find("\"exp\":" + std::to_string(1793016000 + kDefaultTokenLifetime)));
  EXPECT_NE(std::string::npos, json.find("\"aud\":\"mqtt.meshview.dk\""));
  EXPECT_NE(std::string::npos, json.find("\"owner\":\"0123456789ABCDEF"));
  EXPECT_NE(std::string::npos, json.find("\"email\":\"owner@example.dk\""));
  EXPECT_NE(std::string::npos, json.find("\"client\":\"meshmaster-agent/test\""));
}

TEST(Clock, TheTokenIsRenewedFiveMinutesBeforeItExpiresWithANewSession) {
  Rig r;
  r.connectSlot1();
  const std::string first = r.client[0].lastOpen().password;
  // Lifetime 86 400 for slot 1, renewal buffer 300: nothing until exp - 300.
  r.tick((kDefaultTokenLifetime - 301) * 1000);
  r.tick();
  EXPECT_EQ(SlotState::Connected, r.state(0));
  EXPECT_EQ(1u, r.client[0].opens.size());
  EXPECT_EQ(0u, r.link.view(0).stats.renewals);
  r.tick(1000);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0)) << "closed and opened again with a new token";
  ASSERT_EQ(2u, r.client[0].opens.size());
  EXPECT_NE(first, r.client[0].lastOpen().password);
  EXPECT_EQ(1u, r.link.view(0).stats.renewals);
  EXPECT_EQ(1, r.client[0].closes);
  r.client[0].accept();
  r.tick();
  EXPECT_EQ(SlotState::Connected, r.state(0));
  EXPECT_EQ(0u, r.link.view(0).stats.errors) << "a renewal is not a failure";
}

TEST(Clock, TheSecondSlotsTokenExpiresEarlierSoTheTwoDoNotRenewTogether) {
  Rig r;
  r.settings.slot[1].preset = "meshmapper";
  r.connectSlot1();
  r.tick(kHeapRecheckMs);
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(1));
  r.client[1].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(1));
  // Slot 2's lifetime is 86 100: it renews 300 s before slot 1 does.
  const uint32_t slot2Lifetime = tokenLifetime(0, 1);
  EXPECT_EQ(86100u, slot2Lifetime);
  r.tick((slot2Lifetime - 300) * 1000);
  r.tick();
  EXPECT_EQ(1u, r.link.view(1).stats.renewals);
  EXPECT_EQ(0u, r.link.view(0).stats.renewals);
}

// ---- the heap -----------------------------------------------------------------------------------

TEST(Heap, ASlotOpensOnlyAboveTheReserveAndLooksAgainEveryFiveSeconds) {
  Rig r;
  g_free = r.link.gateNeedBytes() - 1;
  r.configure();
  r.link.setLinkUp(true);
  r.tick();
  SlotView v = r.link.view(0);
  EXPECT_EQ(SlotState::WaitingForHeap, v.state);
  EXPECT_EQ(0u, r.client[0].opens.size());
  EXPECT_NE(std::string::npos, std::string(v.lastError).find("heap "));
  EXPECT_NE(std::string::npos, logText().find("waiting for heap"));

  g_free = 200 * 1024;
  r.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(0)) << "not before the recheck";
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));

  // The largest block alone can hold a slot back: free heap in fragments is no handshake. On a
  // V3 it must hold a TLS content buffer; on a V4 the buffers are PSRAM's and the internal block
  // only has to hold the handshake's largest internal allocation.
  Rig f(kHeltecV3);
  g_largest = kTlsBufferBytes - 1;
  f.configure();
  f.link.setLinkUp(true);
  f.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, f.state(0));
  Rig g;
  g_largest = kPsramThresholdBytes - 1;
  g.configure();
  g.link.setLinkUp(true);
  g.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, g.state(0));
  g_largest = kPsramThresholdBytes;
  g.tick(kHeapRecheckMs);
  g.tick();
  EXPECT_EQ(SlotState::Connecting, g.state(0));
}

// The gate is the board's figures plus what the uplink's last call dipped (tasks p1.8-31 and
// p1.9-37). On a Heltec V3 with the figures the walk of 2 November measured, the conservative dip
// - the walk's one handshake, 26 404 - asks for 66 352, which a board busier than the walk's does
// not have; the call over the kept connection that dipped 6 404 is what the gate then counts, and
// the slot opens on the next look. The memory line says which figure is in force and where it
// came from.
TEST(Heap, TheGateIsTheBoardsFiguresPlusWhatTheUplinkLastDipped) {
  Rig r(kHeltecV3);
  EXPECT_EQ(19468u, kHeltecV3.slotInternalBytes) << "120 392 free with no slot, 100 924 with one (2 Nov 2026)";
  EXPECT_EQ(26404u, kHeltecV3.uplinkDipBytes) << "the walk's one handshake: 120 392 -> 93 988";
  EXPECT_EQ(19468u + 26404u + kHeapFloorBytes + kGateMarginBytes, r.link.gateNeedBytes());
  EXPECT_FALSE(r.link.uplinkDipMeasured());
  g_free = 60000;
  g_largest = 51000;
  r.configure();
  r.link.setLinkUp(true);
  r.tick();
  ASSERT_EQ(SlotState::WaitingForHeap, r.state(0));
  EXPECT_STREQ("heap 60000 free, largest block 51000; needs 66352 and 17408", r.link.view(0).lastError);
  char line[400];
  r.link.describeGate(line, sizeof line);
  EXPECT_EQ(0u, std::string(line).find("heltec_v3 opens 2 slot(s) while free heap >= 66352 (one slot 19468 + the uplink's dip 26404 assumed + floor 16384 + margin 4096) and the largest block >= 17408 (now 60000 and 51000)")) << line;
  EXPECT_NE(std::string::npos, std::string(line).find("a call under the floor closes the highest slot for 10 min")) << line;

  // The walk's own call over the kept connection: 120 392 free before it, 113 988 lowest during.
  r.link.onUplinkCall(120392, 113988, 120300);
  EXPECT_TRUE(r.link.uplinkDipMeasured());
  EXPECT_EQ(6404u, r.link.uplinkDipBytes());
  EXPECT_EQ(19468u + 6404u + kHeapFloorBytes + kGateMarginBytes, r.link.gateNeedBytes());
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));
  r.link.describeGate(line, sizeof line);
  EXPECT_NE(std::string::npos, std::string(line).find("the uplink's dip 6404 measured")) << line;
  EXPECT_NE(std::string::npos, std::string(line).find(", its last call's lowest 113988")) << line;
  EXPECT_EQ(std::string::npos, std::string(line).find("psram")) << "a V3 has none: " << line;

  // A handshake call later dips more, and the gate follows it on its next look: the walk's own
  // slot handshake, 100 924 free before it and 74 960 lowest during.
  r.link.onUplinkCall(100924, 74960, 100800);
  EXPECT_EQ(25964u, r.link.uplinkDipBytes());
}

// The gate keeps watching after a slot is open (task p1.8-31): a call that went through but
// dipped under the floor closes the highest slot for ten minutes, counted as *gave way*; a
// second one closes the next. A call at the floor exactly closes nothing.
TEST(Heap, ACallThatDipsUnderTheFloorClosesSlot2AndKeepsSlot1ThenASecondDipClosesSlot1) {
  Rig r;
  r.settings.slot[1].preset = "meshmapper";
  r.connectSlot1();
  r.tick(kHeapRecheckMs);
  r.tick();
  r.client[1].accept();
  r.tick();
  ASSERT_EQ(2, r.link.connectedSlots());

  r.link.onUplinkCall(60000, kHeapFloorBytes, 58000);
  EXPECT_EQ(2, r.link.connectedSlots()) << "at the floor is not under it";

  r.link.onUplinkCall(60000, kHeapFloorBytes - 1, 58000);
  EXPECT_EQ(SlotState::Connected, r.state(0)) << "slot 1 keeps its session";
  SlotView v = r.link.view(1);
  EXPECT_EQ(SlotState::WaitingForHeap, v.state);
  EXPECT_EQ(1u, v.stats.heapYields);
  EXPECT_EQ(kHeapYieldMs, v.waitMs);
  EXPECT_EQ(1, r.client[1].closes);
  EXPECT_STREQ("gave way to the uplink, whose call dipped to 16383 free, under the floor of 16384", v.lastError);
  EXPECT_NE(std::string::npos, logText().find("slot 2 meshmapper: closed for 10 min, the MeshMaster call dipped to 16383 free, under the floor of 16384 (gave way 1 time(s))"));

  r.link.onUplinkCall(60000, 10000, 58000);
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(0));
  EXPECT_EQ(1u, r.link.view(0).stats.heapYields);
  EXPECT_EQ(1, r.client[0].closes);
  EXPECT_EQ(0, r.link.connectedSlots());

  // Nothing is up: a third dip is recorded for the gate and closes nothing more.
  r.link.onUplinkCall(60000, 10000, 58000);
  EXPECT_EQ(1u, r.link.view(0).stats.heapYields);
  EXPECT_EQ(1u, r.link.view(1).stats.heapYields);
  EXPECT_EQ(50000u, r.link.uplinkDipBytes());
}

// Two slots on either board since task p1.9-37 (observer/Board.h): the walk of 2 November put a
// slot at 19 468 bytes after the lighter TLS of p1.9-36, and a V3 fits two of them beside the
// uplink's handshake. The refusal is still the seam for a board that fits one, exercised here
// through a profile of this test's own: a slot 2 stored in such a board reports off with the
// reason, in the slot's line and on the log, and counts one configured slot.
TEST(Heap, BothBoardsOpenTwoSlotsAndABoardWithOneRefusesSlot2WithTheReason) {
  constexpr BoardProfile kOneSlot = {"one_slot",
                                     1,
                                     false,
                                     kHeltecV3.slotInternalBytes,
                                     0,
                                     kHeltecV3.uplinkDipBytes,
                                     "this test's own profile",
                                     "this test's own profile",
                                     true};
  Rig one(kOneSlot);
  one.settings.slot[1].preset = "meshmapper";
  one.configure();
  one.link.setLinkUp(true);
  one.tick();
  EXPECT_EQ(SlotState::Connecting, one.state(0));
  EXPECT_EQ(SlotState::Off, one.state(1));
  EXPECT_FALSE(one.link.view(1).configured);
  EXPECT_EQ(1, one.link.configuredSlots());
  EXPECT_EQ(0u, one.client[1].opens.size());
  char line[320];
  one.link.describe(1, line, sizeof line);
  EXPECT_STREQ("slot 2 meshmapper: off (this board has memory for one broker only)", line);
  EXPECT_NE(std::string::npos, logText().find("observer: slot 2 off (this board has memory for one broker only)"));
  EXPECT_EQ(1, one.link.board().slots);
  // An empty slot 2 on such a board is not a fault, and says so as before.
  one.settings.slot[1].preset = "none";
  one.configure();
  one.link.describe(1, line, sizeof line);
  EXPECT_STREQ("slot 2 none: off (preset is none)", line);

  // Both boards this repository builds open both slots, and nothing is refused on either.
  Rig v3(kHeltecV3);
  v3.settings.slot[1].preset = "meshmapper";
  v3.connectSlot1();
  v3.tick(kHeapRecheckMs);
  v3.tick();
  ASSERT_EQ(SlotState::Connecting, v3.state(1));
  v3.client[1].accept();
  v3.tick();
  EXPECT_EQ(2, v3.link.connectedSlots());
  EXPECT_EQ(2, v3.link.board().slots);
  EXPECT_STREQ("heltec_v3", v3.link.board().name);
  EXPECT_EQ(2, v3.link.configuredSlots());

  Rig v4;
  v4.settings.slot[1].preset = "meshmapper";
  v4.connectSlot1();
  v4.tick(kHeapRecheckMs);
  v4.tick();
  ASSERT_EQ(SlotState::Connecting, v4.state(1));
  v4.client[1].accept();
  v4.tick();
  EXPECT_EQ(2, v4.link.connectedSlots());
  EXPECT_EQ(2, v4.link.board().slots);
  EXPECT_STREQ("heltec_v4", v4.link.board().name);
}

// The profile is the board's **name** and not whether the build has PSRAM (task p1.28-81).
// Until then src/observer/Board.cpp chose by BOARD_HAS_PSRAM, which the ThinkNode M7's board
// definition carries too - so an M7 would have been given a Heltec V4's profile, a Heltec V4's
// name in `get mqtt.status` and a Heltec V4's panel, which it does not have. A name no profile
// is called gets the V3's: the least of everything.
TEST(Heap, AProfileIsTheBoardsNameAndNotWhetherTheBuildHasPsram) {
  EXPECT_STREQ("thinknode_m7", profileForName("thinknode_m7").name);
  EXPECT_STREQ("heltec_v3", profileForName("heltec_v3").name);
  EXPECT_STREQ("heltec_v4", profileForName("heltec_v4").name);
  EXPECT_STREQ("heltec_v3", profileForName("a board nobody has written down").name) << "the least of everything";
  EXPECT_STREQ("heltec_v3", profileForName(nullptr).name);

  // The M7 has PSRAM, as a V4 does, and is still not a V4: its own figures, its own name, and no
  // panel where both Heltecs have one.
  const BoardProfile& m7 = profileForName("thinknode_m7");
  EXPECT_TRUE(m7.psram);
  EXPECT_FALSE(m7.panel) << "no display is fitted and none is built into the image";
  EXPECT_TRUE(kHeltecV3.panel);
  EXPECT_TRUE(kHeltecV4.panel);
  EXPECT_EQ(2, m7.slots);
  EXPECT_EQ(kHeltecV3.slotInternalBytes, m7.slotInternalBytes) << "the V3's measured figure, unreduced";
  EXPECT_EQ(kHeltecV4.slotPsramBytes, m7.slotPsramBytes) << "the same buffers as a V4 borrows there";
  EXPECT_EQ(kHeltecV3.uplinkDipBytes, m7.uplinkDipBytes) << "the V3's measured handshake";
}

// A V4 counts both heaps: the slot's TLS buffers are PSRAM's (src/platform/TlsHeap.cpp), so the
// gate wants PSRAM for them and a block the size of one, and the memory line says so.
TEST(Heap, AV4WaitsForPsramAsWellAsInternalHeap) {
  Rig r;
  EXPECT_TRUE(kHeltecV4.psram);
  EXPECT_EQ(40960u, kHeltecV4.slotPsramBytes) << "the 16 KB in-buffer, the 4 KB out-buffer and the handshake's own";
  EXPECT_EQ(kHeltecV3.slotInternalBytes, kHeltecV4.slotInternalBytes) << "the V3's measured figure, unreduced (task p1.9-37)";
  g_psramFree = kHeltecV4.slotPsramBytes - 1;
  r.configure();
  r.link.setLinkUp(true);
  r.tick();
  ASSERT_EQ(SlotState::WaitingForHeap, r.state(0));
  EXPECT_EQ(0u, std::string(r.link.view(0).lastError).find("psram ")) << r.link.view(0).lastError;
  g_psramFree = 1500 * 1024;
  g_psramLargest = kTlsBufferBytes - 1;
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(0)) << "a block the size of a content buffer, or no buffer";
  g_psramLargest = kTlsBufferBytes;
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));
  char line[400];
  r.link.describeGate(line, sizeof line);
  EXPECT_EQ(0u, std::string(line).find("heltec_v4 opens 2 slot(s) while free heap >= ")) << line;
  EXPECT_NE(std::string::npos, std::string(line).find("; and psram >= 40960 with a 17408 block (now 1536000 and 17408): the TLS buffers")) << line;
}

TEST(Heap, TheUplinksMemoryFailureTakesTheHighestSlotDownForTenMinutes) {
  Rig r;
  r.settings.slot[1].preset = "meshmapper";
  r.connectSlot1();
  r.tick(kHeapRecheckMs);
  r.tick();
  r.client[1].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(0));
  ASSERT_EQ(SlotState::Connected, r.state(1));
  EXPECT_EQ(2, r.link.connectedSlots());

  r.link.onUplinkMemoryFailure();
  EXPECT_EQ(SlotState::Connected, r.state(0)) << "slot 1 keeps its session";
  SlotView v = r.link.view(1);
  EXPECT_EQ(SlotState::WaitingForHeap, v.state);
  EXPECT_EQ(1u, v.stats.heapYields);
  EXPECT_EQ(kHeapYieldMs, v.waitMs);
  EXPECT_EQ(1, r.client[1].closes);
  EXPECT_NE(std::string::npos, logText().find("slot 2 meshmapper: closed for 10 min"));

  // Nothing for ten minutes, however much heap there is...
  r.tick(kHeapYieldMs - 1000);
  r.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(1));
  EXPECT_EQ(1u, r.client[1].opens.size());
  // ...then it opens again.
  r.tick(1000);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(1));
  EXPECT_EQ(2u, r.client[1].opens.size());

  // A second failure with slot 2 down for another reason takes slot 1, the only one up.
  r.client[1].fail(ErrorKind::Other, "the host did not answer");
  r.tick();
  ASSERT_EQ(SlotState::BackingOff, r.state(1));
  r.link.onUplinkMemoryFailure();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(0));
  EXPECT_EQ(1u, r.link.view(0).stats.heapYields);
}

TEST(Heap, OneHandshakeAtATime) {
  Rig r;
  r.settings.slot[1].preset = "meshmapper";
  r.configure();
  r.link.setLinkUp(true);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(1));
  EXPECT_STREQ("waiting for the other slot's handshake", r.link.view(1).lastError);
  EXPECT_EQ(0u, r.client[1].opens.size());
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(1)) << "slot 1 is still in its handshake";
  r.client[0].accept();
  r.tick();
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(1));
}

TEST(Heap, AClientThatRanOutOfMemoryWaitsForHeapRatherThanBackingOff) {
  Rig r;
  r.startSlot1();
  r.client[0].fail(ErrorKind::NoMemory, "no memory for the TLS session (-0x7f00)");
  r.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(0));
  // ...and says what the heap was when it failed (task p1.32-94, deliverable 5): the reason it
  // always had, and then the two figures.
  EXPECT_STREQ("no memory for the TLS session (-0x7f00); heap 204800 free, largest block 102400",
               r.link.view(0).lastError);
  EXPECT_EQ(1u, r.link.view(0).stats.errors);
}

// ---- one handshake at a time, the uplink's included (task p1.32-94) ---------------------------

// The acceptance criterion, as its name: two slots and an uplink driven at random for a thousand
// steps, with no two handshakes ever overlapping and no call of the uplink's ever waiting longer
// than the bound. The slots' handshakes take 1 200 ms here (sixty looks of the turn's twenty),
// which is what a handshake against a broker takes; the case where one never ends is below.
TEST(Handshakes, NoTwoHandshakesOverlapAndTheUplinkNeverWaitsMoreThanFifteenSeconds) {
  Rig r(kHeltecV3);
  r.settings.slot[1].preset = "meshmapper";
  r.configure();
  r.link.setLinkUp(true);
  g_handshakeLooks = 60;  // 60 x kHandshakeLookMs = 1 200 ms: an ordinary handshake
  FakeUplink uplink;

  uint32_t seed = 0x5A17C0DEu;
  auto next = [&seed]() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
  };

  int bothConnecting = 0;
  int everConnected = 0;
  for (int step = 0; step < 1000; step++) {
    switch (next() % 6) {
      case 0:
        r.tick();
        break;
      case 1:
        advance(1000);
        break;
      case 2: {
        const int slot = static_cast<int>(next() % kSlots);
        if (r.state(slot) == SlotState::Connecting) {
          if (next() % 4 == 0) {
            r.client[slot].fail(ErrorKind::Other, "the host did not answer");
          } else {
            r.client[slot].accept();
          }
        } else if (r.state(slot) == SlotState::Connected && next() % 8 == 0) {
          r.client[slot].drop();
        }
        break;
      }
      case 3:
        uplink.answer = next() % 8 != 0;
        uplink.call(r.turn);
        break;
      case 4:
        g_free = next() % 2 == 0 ? 200u * 1024u : r.link.gateNeedBytes() - 1;
        break;
      default:
        r.tick(kHeapRecheckMs);
        break;
    }
    // The invariant, after every step: at most one handshake is in flight on this board - the
    // turn's own answer, and the state machine's.
    int connecting = 0;
    for (int i = 0; i < kSlots; i++) {
      if (r.state(i) == SlotState::Connecting) connecting++;
      if (r.state(i) == SlotState::Connected) everConnected++;
    }
    ASSERT_LE(connecting, 1) << "two slots in a handshake at step " << step;
    if (connecting > 1) bothConnecting++;
  }

  EXPECT_EQ(0, bothConnecting);
  EXPECT_GT(everConnected, 0) << "the run never got a slot connected: it proved nothing";
  EXPECT_GT(uplink.handshakesSeen, 0) << "the uplink never made a handshake: it proved nothing";
  EXPECT_GT(uplink.callsSeen, uplink.handshakesSeen)
      << "every call of the run made a handshake: the kept connection was never reused, so the "
         "rule of task p1.31-95 was never reached";
  EXPECT_EQ(0, uplink.overlaps)
      << "a call of the uplink's ran while a slot was in its handshake, and none of this run's "
         "waited the whole bound";
  EXPECT_LE(uplink.longestWaitMs, mm::platform::kHandshakeWaitMs)
      << "a call waited longer than the bound; the longest was " << uplink.longestWaitMs << " ms";
  EXPECT_GT(r.turn.stats().uplinkWaits, 0u) << "no call ever had to wait: the test did not reach the rule";
  EXPECT_EQ(0u, r.turn.stats().uplinkWentAnyway) << "an ordinary handshake ends well inside the bound";
}

// ...and a slot whose handshake never ends does not hold the uplink for longer than the bound:
// the call goes, because the uplink is never the one to lose.
TEST(Handshakes, ACallWaitsTheBoundAndThenGoesAnyway) {
  Rig r(kHeltecV3);
  r.startSlot1();
  ASSERT_EQ(0, r.turn.slotHandshaking()) << "slot 1 holds the turn while it is connecting";
  g_handshakeLooks = 1000000;  // a handshake that never answers
  FakeUplink uplink;
  const uint32_t began = g_millis;
  uplink.call(r.turn);
  const uint32_t waited = g_millis - began;
  EXPECT_GE(waited, mm::platform::kHandshakeWaitMs);
  EXPECT_LT(waited, mm::platform::kHandshakeWaitMs + 1000u) << "waited " << waited << " ms";
  EXPECT_EQ(1u, r.turn.stats().uplinkWaits);
  EXPECT_EQ(1u, r.turn.stats().uplinkWentAnyway);
  EXPECT_EQ(1, uplink.handshakesSeen) << "the call was made all the same";
  EXPECT_EQ(0, r.turn.slotHandshaking()) << "and the slot still holds its own turn";
}

// A call of the uplink that reuses what is kept makes no handshake of its own - and on a board
// that takes turns it waits for a slot's handshake all the same (task p1.31-95). It takes 6 000
// to 9 000 bytes while it runs, and a slot's handshake has none to spare: Risskov's post of
// 22:24:46 on 16 December fell inside slot 2's handshake and the two together took the board to
// 2 740 free bytes.
TEST(Handshakes, ACallOverAKeptConnectionWaitsOnABoardThatTakesTurns) {
  Rig r(kHeltecV3);
  FakeUplink uplink;
  uplink.call(r.turn);  // the first call: a handshake, with no slot in one
  ASSERT_EQ(1, uplink.handshakesSeen);
  ASSERT_TRUE(uplink.alive) << "the server kept it, so the next call is a reuse";
  r.startSlot1();
  ASSERT_EQ(0, r.turn.slotHandshaking());
  g_handshakeLooks = 60;  // an ordinary handshake: 1 200 ms
  const uint32_t began = g_millis;
  uplink.call(r.turn);  // the second: no handshake of its own, and it still waits for the slot's
  EXPECT_EQ(2, uplink.callsSeen);
  EXPECT_EQ(1, uplink.handshakesSeen) << "the kept connection was reused";
  EXPECT_EQ(1u, r.turn.stats().uplinkWaits) << "and it waited for the slot all the same";
  EXPECT_EQ(0u, r.turn.stats().uplinkWentAnyway) << "an ordinary handshake ends inside the bound";
  EXPECT_EQ(0, uplink.overlaps) << "so the call did not run inside the slot's handshake";
  const uint32_t waited = g_millis - began;
  EXPECT_GE(waited, mm::platform::kHandshakeLookMs);
  EXPECT_LT(waited, mm::platform::kHandshakeWaitMs) << "waited " << waited << " ms";
  EXPECT_EQ(-1, r.turn.slotHandshaking()) << "the slot's handshake had ended when the call went";
}

// ...and on a board that takes no turns it waits for nothing, as no call of a V4's ever has.
TEST(Handshakes, ACallOverAKeptConnectionWaitsForNothingOnABoardWithPsram) {
  Rig r;  // a Heltec V4
  ASSERT_FALSE(r.turn.oneAtATime());
  FakeUplink uplink;
  uplink.call(r.turn);  // the first call: a handshake
  ASSERT_EQ(1, uplink.handshakesSeen);
  r.startSlot1();
  ASSERT_EQ(SlotState::Connecting, r.state(0));
  EXPECT_EQ(-1, r.turn.slotHandshaking()) << "no slot of a V4's takes the turn";
  g_handshakeLooks = 1000000;
  const uint32_t began = g_millis;
  uplink.call(r.turn);  // the second: the connection is kept, so no handshake and no wait
  EXPECT_EQ(2, uplink.callsSeen);
  EXPECT_EQ(1, uplink.handshakesSeen);
  EXPECT_EQ(began, g_millis) << "a reused connection on a board with psram must not wait a ms";
  EXPECT_EQ(0u, r.turn.stats().uplinkWaits);
}

// ---- the gate asks for the handshake (task p1.32-94, deliverable 3) --------------------------

// Until a handshake has been measured on this boot the gate is task p1.8-31's and nothing else;
// after that it asks for what that handshake actually took, over the floor. The figures below
// are Risskov's own shape: an uplink whose last call dipped almost nothing over the kept
// connection, so the sum is small, and a slot handshake of 26 404 bytes, which the sum does not
// cover.
TEST(Handshakes, TheGateAsksForWhatASlotsHandshakeWasMeasuredTaking) {
  Rig r(kHeltecV3);
  // A small, measured uplink dip: the sum becomes 19 468 + 2 000 + 16 384 + 4 096 = 41 948.
  r.link.onUplinkCall(40000, 38000, 39900);
  ASSERT_EQ(2000u, r.link.uplinkDipBytes());
  ASSERT_EQ(41948u, r.link.gateNeedBytes());
  EXPECT_FALSE(r.link.lastHandshake().any) << "nothing measured yet: the gate is today's";

  g_free = 42000;
  g_largest = 60000;
  r.configure();
  r.link.setLinkUp(true);
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(0)) << "42 000 is over the sum, and no handshake is known";

  // The client measured one: 26 404 bytes, the walk's own slot handshake rounded up to the
  // uplink's figure. The gate now wants 26 404 + 16 384 = 42 788, which 42 000 is not.
  r.measureHandshake(0, 100924, 74520);
  r.client[0].fail(ErrorKind::Other, "the host did not answer");
  r.tick();
  ASSERT_EQ(SlotState::BackingOff, r.state(0));
  ASSERT_EQ(26404u, r.link.view(0).handshake.took()) << "the client's own measurement, read every pass";
  advance(kMaxBackoffMs);
  r.tick();
  ASSERT_EQ(SlotState::WaitingForHeap, r.state(0));
  EXPECT_STREQ("heap 42000 free, the last handshake took 26404, floor 16384", r.link.view(0).lastError);
  EXPECT_TRUE(r.link.lastHandshake().any);
  EXPECT_EQ(26404u, r.link.lastHandshake().took());

  // The memory line says the second condition and the figure it is made of.
  char line[480];
  r.link.describeGate(line, sizeof line);
  EXPECT_NE(std::string::npos, std::string(line).find("; a measured slot handshake took 26404, so free heap >= 42788 too"))
      << line;

  // And the `handshake` line of `get mqtt.status` says what it cost and how long ago.
  r.link.describeHandshake(0, line, sizeof line);
  EXPECT_EQ(0u, std::string(line).find("slot 1: 100924 free before, 74520 the least during (26404 taken), ")) << line;
  r.link.describeHandshake(1, line, sizeof line);
  EXPECT_STREQ("slot 2: none measured yet", line);

  // The heap allows it: 42 788 and it opens, on the next look.
  g_free = 42788;
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));
}

// A board whose heap holds one slot runs one and waits for the other: **no rule picks which
// broker** - the lower slot is simply the one that opened first, because the slots are tried in
// order - and waiting-for-heap is not an error (task p1.32-94, deliverable 4). `status`'s own
// words for it are src/observer/Observer.cpp's, which no host build compiles; test/test_observer
// greps the line.
TEST(Handshakes, AV3WithRoomForOneRunsTheLowerSlotAndTheOtherWaits) {
  Rig r(kHeltecV3);
  r.settings.slot[1].preset = "meshmapper";
  g_free = 70000;
  g_largest = 60000;
  r.connectSlot1();
  ASSERT_EQ(SlotState::Connected, r.state(0));
  // The slot it opened cost the heap what a slot costs, and now there is not enough for a second.
  g_free = r.link.gateNeedBytes() - 1;
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(1));
  EXPECT_EQ(1, r.link.connectedSlots());
  EXPECT_EQ(2, r.link.configuredSlots());
  EXPECT_EQ(0u, r.client[1].opens.size()) << "the second slot never opened: nothing failed";
  EXPECT_EQ(0u, r.link.view(1).stats.errors) << "and nothing is counted as an error";
  EXPECT_EQ(0u, r.link.view(1).stats.refusals);
  EXPECT_EQ(0u, r.link.view(1).stats.heapYields) << "it never gave way: it never had a session";
  EXPECT_EQ(0u, r.link.transportErrors());
  EXPECT_EQ(0u, r.link.heapYields());
  // It is still looking, every five seconds, for ever.
  EXPECT_LE(r.link.view(1).waitMs, kHeapRecheckMs);
  char line[320];
  r.link.describe(1, line, sizeof line);
  EXPECT_NE(std::string::npos, std::string(line).find("waiting for heap since ")) << line;

  // And when the heap allows it, it opens - the higher slot, as the lower one already has its
  // session and keeps it.
  g_free = 200 * 1024;
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(1));
  EXPECT_EQ(SlotState::Connected, r.state(0));
}

// ---- the two counters the heartbeat carries (task p1.32-94, deliverable 6) --------------------

TEST(Handshakes, TheTwoCountersAreEverySlotsSinceBoot) {
  Rig r;
  r.settings.slot[1].preset = "meshmapper";
  r.connectSlot1();
  r.tick(kHeapRecheckMs);
  r.tick();
  r.client[1].accept();
  r.tick();
  ASSERT_EQ(2, r.link.connectedSlots());
  EXPECT_EQ(0u, r.link.heapYields());
  EXPECT_EQ(0u, r.link.transportErrors());

  // A call that dipped under the floor: the highest slot gave way.
  r.link.onUplinkCall(60000, kHeapFloorBytes - 1, 58000);
  EXPECT_EQ(1u, r.link.heapYields());
  EXPECT_EQ(0u, r.link.transportErrors());

  // ...and a transport error on the other.
  r.client[0].fail(ErrorKind::Other, "transport error (esp 0x0, tls -0x0000)");
  r.tick();
  EXPECT_EQ(1u, r.link.heapYields());
  EXPECT_EQ(1u, r.link.transportErrors());

  // A second yield, of the slot that is left: both counters are the sum over the slots.
  r.link.onUplinkMemoryFailure();
  EXPECT_EQ(1u, r.link.heapYields()) << "nothing was up to give way";
  EXPECT_EQ(1u, r.link.transportErrors());
}

// And the other half: a slot does not begin to connect while a call of the uplink is in flight.
// On this firmware the two run on the same task, so this is a guard and not a race - and it is
// the guard that would hold if an observer pass were ever taken from inside a call.
TEST(Handshakes, ASlotDoesNotBeginAHandshakeWhileACallIsInFlight) {
  Rig r(kHeltecV3);
  r.configure();
  r.link.setLinkUp(true);
  r.turn.callBegan();
  r.tick();
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(0));
  EXPECT_STREQ("waiting for the uplink's call to end", r.link.view(0).lastError);
  EXPECT_EQ(0u, r.client[0].opens.size());
  EXPECT_EQ(1u, r.turn.stats().slotsHeldBack);

  r.turn.callEnded();
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));
}

// Both directions of the bargain in one run, and **neither waits for ever** (task p1.31-95,
// deliverable 2). A call asks while slot 1 is in its handshake and waits for it; the handshake
// ends inside the bound and the call goes. From inside that same wait - which is the only moment
// on a board where "while a call is in flight" exists, the loop task being the one that waits and
// the one that asks - an observer pass runs and slot 2 asks: it is answered exactly as task 94
// answered it, *waiting for the uplink's call to end*, and counted. Then the call returns and
// slot 2 opens on its next look. Nothing here is a race; both ends are bounded, and that is what
// the test says.
//
// The handshake is made to last six seconds so that the pass inside the wait falls past slot 2's
// own five-second look (kHeapRecheckMs); a waiting slot that is not due looks at nothing, and the
// moment this test is about would never happen. Six is still well inside the fifteen.
TEST(Handshakes, ASlotThatAsksWhileACallIsInFlightAndACallThatAsksWhileASlotHandshakesBothEnd) {
  Rig r(kHeltecV3);
  r.settings.slot[1].preset = "meshmapper";
  r.startSlot1();
  ASSERT_EQ(0, r.turn.slotHandshaking()) << "slot 1 holds the turn while it is connecting";
  ASSERT_EQ(SlotState::WaitingForHeap, r.state(1)) << "slot 2 waits for the other slot's handshake";

  FakeUplink uplink;
  g_handshakeLooks = 300;     // slot 1's handshake: 6 000 ms, past slot 2's look and inside the bound
  g_restPass = &r.link;       // ...and an observer pass from inside the wait
  const uint32_t began = g_millis;
  uplink.call(r.turn);
  g_restPass = nullptr;

  // The call ended: it waited for slot 1 and then went, with the slot's handshake over.
  const uint32_t waited = g_millis - began;
  EXPECT_EQ(1u, r.turn.stats().uplinkWaits);
  EXPECT_EQ(0u, r.turn.stats().uplinkWentAnyway);
  EXPECT_GT(waited, kHeapRecheckMs) << "waited " << waited << " ms";
  EXPECT_LT(waited, mm::platform::kHandshakeWaitMs) << "waited " << waited << " ms";
  EXPECT_EQ(1, uplink.callsSeen);
  EXPECT_EQ(0, uplink.overlaps);
  EXPECT_EQ(SlotState::Connected, r.state(0)) << "the pass inside the wait took slot 1's event";

  // And the slot that asked while the call was in flight was told to wait, and counted.
  EXPECT_EQ(SlotState::WaitingForHeap, r.state(1));
  EXPECT_STREQ("waiting for the uplink's call to end", r.link.view(1).lastError);
  EXPECT_EQ(1u, r.turn.stats().slotsHeldBack);
  EXPECT_EQ(0u, r.client[1].opens.size());

  // Both ended: the call is over, and slot 2 opens at its next look.
  EXPECT_FALSE(r.turn.callInFlight());
  r.tick(kHeapRecheckMs);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(1));
  EXPECT_EQ(1u, r.client[1].opens.size());
}

// **A board with PSRAM waits for nothing it did not wait for before.** Its large mbedtls
// allocations go to PSRAM, so two handshakes never meet in its internal heap: the turn is begun
// with `false` and every one of its calls is a no-op. The slot-against-slot rule, which is the
// state machine's own and not the turn's, is untouched there - the test above it holds that.
TEST(Handshakes, ABoardWithPsramTakesNoTurns) {
  Rig r;  // a Heltec V4
  ASSERT_TRUE(kHeltecV4.psram);
  EXPECT_FALSE(r.turn.oneAtATime());
  r.configure();
  r.link.setLinkUp(true);
  r.turn.callBegan();
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0)) << "nothing of a V4's waits for a call in flight";
  EXPECT_EQ(-1, r.turn.slotHandshaking()) << "and no slot of a V4's takes the turn";
  EXPECT_EQ(0u, r.turn.stats().slotsHeldBack);

  g_handshakeLooks = 1000000;
  FakeUplink uplink;
  const uint32_t began = g_millis;
  uplink.call(r.turn);
  EXPECT_EQ(began, g_millis) << "and no call of a V4's waits for a slot";
  EXPECT_EQ(0u, r.turn.stats().uplinkWaits);

  char line[mm::platform::kHandshakeLineCap];
  r.turn.describe(line, sizeof line);
  EXPECT_EQ(0u, std::string(line).find("not on this board: its TLS buffers are in psram")) << line;
}

// ---- the chain -------------------------------------------------------------------------------------

TEST(Chain, AChainThatEndsElsewhereIsTriedAgainstTheCoresBundleOnceThenRefused) {
  Rig r;
  r.settings.slot[0].preset = "custom";
  r.settings.slot[0].server = "wss://broker.example.net:443/mqtt";
  r.settings.slot[0].audience = "broker.example.net";
  r.startSlot1();
  EXPECT_FALSE(r.client[0].lastOpen().bundle);
  r.client[0].fail(ErrorKind::ChainNotVerified, "the certificate chain did not verify (flags 0x8)");
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(0)) << "tried again at once, against the bundle";
  ASSERT_EQ(2u, r.client[0].opens.size());
  EXPECT_TRUE(r.client[0].lastOpen().bundle);
  EXPECT_STREQ("the core's bundle", r.link.view(0).root);
  EXPECT_NE(std::string::npos, logText().find("did not end at ISRG Root X1/X2; trying the core's bundle"));

  r.client[0].fail(ErrorKind::ChainNotVerified, "the certificate chain did not verify (flags 0x8)");
  r.tick();
  EXPECT_EQ(SlotState::BackingOff, r.state(0));
  EXPECT_STREQ("refused: the certificate chain ends at no root this firmware carries nor the core's bundle", r.link.view(0).lastError);
  EXPECT_EQ(2u, r.link.view(0).stats.errors);
  // The choice is remembered: the next attempt is the bundle's.
  r.tick(jittered(5000));
  r.tick();
  ASSERT_EQ(3u, r.client[0].opens.size());
  EXPECT_TRUE(r.client[0].lastOpen().bundle);
}

TEST(Chain, ACustomSlotWithAUsernameSignsInWithItAndNoToken) {
  Rig r;
  r.settings.slot[0].preset = "custom";
  r.settings.slot[0].server = "mqtts://broker.example.net:8883";
  r.settings.slot[0].username = "window";
  r.settings.slot[0].password = "correct horse battery staple";
  r.settings.slot[0].topic = "mesh/{device}/{type}";
  r.startSlot1();
  const Opened& o = r.client[0].lastOpen();
  EXPECT_EQ("window", o.username);
  EXPECT_EQ("correct horse battery staple", o.password);
  EXPECT_EQ("mesh/" + r.pubHex + "/status", o.willTopic);
}

// ---- wifi, settings ------------------------------------------------------------------------------

TEST(Link, WifiGoingDownClosesTheSlotAndComingBackOpensIt) {
  Rig r;
  r.connectSlot1();
  r.link.setLinkUp(false);
  r.tick();
  EXPECT_EQ(SlotState::WaitingForLink, r.state(0));
  EXPECT_EQ(1, r.client[0].closes);
  EXPECT_NE(std::string::npos, logText().find("wifi is down, connection closed"));
  r.tick(60000);
  r.tick();
  EXPECT_EQ(1u, r.client[0].opens.size()) << "nothing while wifi is down";
  r.link.setLinkUp(true);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(0));
  EXPECT_EQ(2u, r.client[0].opens.size());
}

TEST(Settings, AChangeToOneSlotRestartsThatSlotAloneAndTheObserverOffClosesBoth) {
  Rig r;
  r.settings.slot[1].preset = "meshmapper";
  r.connectSlot1();
  r.tick(kHeapRecheckMs);
  r.tick();
  r.client[1].accept();
  r.tick();
  ASSERT_EQ(2, r.link.connectedSlots());

  // mqtt.origin changes nothing about a connection; nothing moves.
  r.settings.origin = "Another";
  r.configure();
  EXPECT_EQ(2, r.link.connectedSlots());
  EXPECT_EQ(0, r.client[0].closes);
  EXPECT_EQ(0, r.client[1].closes);

  // Slot 2 becomes custom: slot 2 starts over, slot 1 keeps its session.
  r.settings.slot[1].preset = "custom";
  r.settings.slot[1].server = "wss://broker.example.net:443/mqtt";
  r.settings.slot[1].audience = "broker.example.net";
  r.configure();
  EXPECT_EQ(SlotState::Connected, r.state(0));
  EXPECT_EQ(SlotState::WaitingForLink, r.state(1));
  EXPECT_EQ(1, r.client[1].closes);
  r.tick();
  EXPECT_EQ(SlotState::Connecting, r.state(1));
  EXPECT_EQ("wss://broker.example.net:443/mqtt", r.client[1].lastOpen().uri);

  // The owner is in every token: both slots start over.
  r.settings.owner = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";
  r.configure();
  EXPECT_EQ(1, r.client[0].closes);
  EXPECT_EQ(2, r.client[1].closes);

  // mqtt.iata unset: the observer is off, every slot closes and is Off.
  r.tick();
  r.client[0].accept();
  r.tick();
  r.settings.iata = "";
  r.configure();
  EXPECT_EQ(SlotState::Off, r.state(0));
  EXPECT_EQ(SlotState::Off, r.state(1));
  EXPECT_EQ(0, r.link.configuredSlots());
  EXPECT_EQ(2, r.client[0].closes);
}

TEST(Settings, TheConsoleLineNamesTheSlotTheStateTheCountsAndTheLastError) {
  Rig r;
  char line[320];
  r.connectSlot1();
  r.link.describe(0, line, sizeof line);
  EXPECT_EQ(0u, std::string(line).find("slot 1 meshview (wss://mqtt.meshview.dk:443/mqtt): connected since 12:00:00, root ISRG Root X1/X2; 1 published, 0 dropped, 0 queued; 1 connects, 0 refusal(s), 0 error(s), 0 renewal(s), gave way 0 time(s); last error: none")) << line;
  r.client[0].refuse("not authorized (CONNACK 5)");
  r.tick();
  r.link.describe(0, line, sizeof line);
  EXPECT_NE(std::string::npos, std::string(line).find("backing off since 12:00:00, next attempt in 4 s")) << line;
  EXPECT_NE(std::string::npos, std::string(line).find("1 refusal(s)")) << line;
  EXPECT_NE(std::string::npos, std::string(line).find("last error: not authorized (CONNACK 5)")) << line;
  r.link.describe(1, line, sizeof line);
  EXPECT_STREQ("slot 2 none: off (preset is none)", line);
}

// The seven words a slot's state can be. They are a **contract** since task p1.7-28: the
// heartbeat carries each slot's state and meshmaster.dk spells the same seven in
// `AgentObserverStates` (its D-46, its task p4.17-140, and the fixtures' own README), which is
// why the enum's names and the words differ in one place - `WaitingForLink` is
// `waiting-for-wifi`, because WiFi is what the owner of a board can see. The server keeps a word
// it has not heard of rather than refusing it, so renaming one here would not break a heartbeat;
// it would quietly change what the exit node's Observer card says, which is worse. This test is
// the fence: a state renamed on this board fails here until meshmaster.dk has heard of it.
TEST(Settings, TheSevenStateWordsAreTheOnesMeshMasterSpells) {
  EXPECT_STREQ("off", slotStateName(SlotState::Off));
  EXPECT_STREQ("waiting-for-wifi", slotStateName(SlotState::WaitingForLink));
  EXPECT_STREQ("waiting-for-clock", slotStateName(SlotState::WaitingForClock));
  EXPECT_STREQ("waiting-for-heap", slotStateName(SlotState::WaitingForHeap));
  EXPECT_STREQ("connecting", slotStateName(SlotState::Connecting));
  EXPECT_STREQ("connected", slotStateName(SlotState::Connected));
  EXPECT_STREQ("backing-off", slotStateName(SlotState::BackingOff));
  // And every one of them is one word of the bound the server puts on the member (32 characters,
  // `AgentObserverRules.StateLength`), with no space in it: a state is a word and not a sentence.
  for (const SlotState state : {SlotState::Off, SlotState::WaitingForLink, SlotState::WaitingForClock,
                                SlotState::WaitingForHeap, SlotState::Connecting, SlotState::Connected,
                                SlotState::BackingOff}) {
    const std::string word = slotStateName(state);
    EXPECT_LE(word.size(), 32u) << word;
    EXPECT_EQ(std::string::npos, word.find(' ')) << word;
  }
}

// ---- the log --------------------------------------------------------------------------------------

TEST(Log, AfterARunTheRingHoldsCountsAndReasonsAndNeverATokenAPasswordOrAPayload) {
  Rig r;
  r.settings.slot[1].preset = "custom";
  r.settings.slot[1].server = "wss://broker.example.net:443/mqtt";
  r.settings.slot[1].username = "window";
  r.settings.slot[1].password = "correct horse battery staple";
  r.connectSlot1();
  const std::string token = r.client[0].lastOpen().password;
  r.tick(kHeapRecheckMs);
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(1));
  r.client[1].refuse("bad username or password (CONNACK 4)");
  r.tick();
  const std::string m = r.packetMessage(42);
  r.link.onPacketMessage(m.c_str(), m.size());
  r.tick();
  r.client[0].drop();
  r.tick();
  r.link.onUplinkMemoryFailure();
  r.link.setLinkUp(false);
  r.tick();

  char ring[mm::LogRing::kCapacity + 1];
  const size_t n = mm::logRing().copyTo(ring, sizeof ring);
  const std::string text(ring, n);
  ASSERT_GT(n, 100u);
  // What is there: the connects, the refusal and its reason, the loss, the wifi.
  EXPECT_NE(std::string::npos, text.find("slot 1 meshview: connected (root ISRG Root X1/X2; 1 connects)"));
  EXPECT_NE(std::string::npos, text.find("slot 2 custom: sign-in refused: bad username or password (CONNACK 4); next attempt in 4 s (1 refusal(s), 0 error(s))"));
  EXPECT_NE(std::string::npos, text.find("slot 1 meshview: connection lost"));
  // What is not: the token, the username it goes with, the password, the payload, the raw hex.
  EXPECT_EQ(std::string::npos, text.find(token));
  EXPECT_EQ(std::string::npos, text.find(token.substr(token.rfind('.') + 1)));  // the signature alone
  EXPECT_EQ(std::string::npos, text.find("v1_"));
  EXPECT_EQ(std::string::npos, text.find("correct horse"));
  EXPECT_EQ(std::string::npos, text.find("DEADBEEF"));
  EXPECT_EQ(std::string::npos, text.find("PACKET"));
  EXPECT_EQ(std::string::npos, text.find("{\""));
  // And the same over every line the sink saw, in case the ring wrapped.
  const std::string all = logText();
  EXPECT_EQ(std::string::npos, all.find(token));
  EXPECT_EQ(std::string::npos, all.find("correct horse"));
  EXPECT_EQ(std::string::npos, all.find("DEADBEEF"));
}

// ---- the neighbours report (task p1.8-33) -------------------------------------------------------

namespace {
int neighboursPublished(const FakeClient& c) {
  int n = 0;
  for (const Published& p : c.published) {
    if (p.topic.find("/neighbors") != std::string::npos) n++;
  }
  return n;
}
const Published* lastNeighbours(const FakeClient& c) {
  for (auto it = c.published.rbegin(); it != c.published.rend(); ++it) {
    if (it->topic.find("/neighbors") != std::string::npos) return &*it;
  }
  return nullptr;
}
}  // namespace

TEST(Neighbours, TheReportGoesToEachConnectedSlotOneAtATimeQosZeroRetainedWhereThePresetAllows) {
  Rig r;
  r.settings.slot[1].preset = "meshmapper";
  r.connectSlot1();
  r.tick(kHeapRecheckMs);  // slot 2 waited for slot 1's handshake and looks again after the recheck
  r.tick();
  r.client[1].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(1));

  const std::string report = "{\"timestamp\":\"2026-10-26T12:00:00.000000+00:00\",\"neighbors\":[]}";
  char why[kReasonCap] = {0};
  // Slot 1's outbox still holds a packet message: nothing is handed over yet, to either slot -
  // the second waits for the first, and the first for its own outbox to drain.
  r.client[0].outbox = 100;
  EXPECT_EQ(Connections::ReportOffer::Queued, r.link.offerNeighbours(report.c_str(), report.size(), why, sizeof why));
  EXPECT_EQ(2, r.link.neighboursPending());
  r.tick();
  EXPECT_EQ(0, neighboursPublished(r.client[0]));
  EXPECT_EQ(0, neighboursPublished(r.client[1]));
  EXPECT_EQ(2, r.link.neighboursPending());
  r.client[0].outbox = 0;
  r.tick();
  EXPECT_EQ(1, neighboursPublished(r.client[0]));
  EXPECT_EQ(1, neighboursPublished(r.client[1]));
  EXPECT_EQ(0, r.link.neighboursPending());
  EXPECT_EQ(2, r.link.neighboursTaken());
  EXPECT_EQ(0, r.link.neighboursFailed());

  const Published* one = lastNeighbours(r.client[0]);
  const Published* two = lastNeighbours(r.client[1]);
  ASSERT_NE(nullptr, one);
  ASSERT_NE(nullptr, two);
  EXPECT_EQ("meshcore/AAR/" + r.pubHex + "/neighbors", one->topic);
  EXPECT_EQ(report, one->payload);
  EXPECT_EQ(0, one->qos);
  EXPECT_FALSE(one->retain) << "meshview takes no retained message";
  EXPECT_EQ(0, two->qos);
  EXPECT_TRUE(two->retain) << "meshmapper does, as its status is";
  EXPECT_NE(std::string::npos, logText().find("the neighbours report (") );
  EXPECT_EQ(std::string::npos, logText().find("timestamp")) << "the report's bytes are never in the log";
}

TEST(Neighbours, TheReportIsSkippedWhenTheGateSaysNoAndTheReasonSaysWhy) {
  Rig r;
  r.connectSlot1();
  const std::string report(5000, 'x');
  // The gate for a publish: the outbox's copy, the uplink's next dip, the floor and the margin.
  g_free = static_cast<uint32_t>(report.size()) + r.link.uplinkDipBytes() + kHeapFloorBytes + kGateMarginBytes - 1;
  char why[kReasonCap] = {0};
  EXPECT_EQ(Connections::ReportOffer::SkippedHeap, r.link.offerNeighbours(report.c_str(), report.size(), why, sizeof why));
  EXPECT_NE(std::string::npos, std::string(why).find("heap ")) << why;
  EXPECT_NE(std::string::npos, std::string(why).find("5000-byte report")) << why;
  EXPECT_EQ(0, r.link.neighboursPending());
  r.tick();
  EXPECT_EQ(0, neighboursPublished(r.client[0]));
  EXPECT_NE(std::string::npos, logText().find("the neighbours report is skipped this cycle"));
  // One byte more, and it goes.
  g_free += 1;
  EXPECT_EQ(Connections::ReportOffer::Queued, r.link.offerNeighbours(report.c_str(), report.size(), why, sizeof why));
  r.tick();
  EXPECT_EQ(1, neighboursPublished(r.client[0]));
  // The largest block alone holds it back too: the outbox's copy is one allocation.
  g_largest = static_cast<uint32_t>(report.size()) + 255;
  EXPECT_EQ(Connections::ReportOffer::SkippedHeap, r.link.offerNeighbours(report.c_str(), report.size(), why, sizeof why));
}

TEST(Neighbours, NoConnectedSlotIsNoReportAndASlotThatDropsBeforeTakingItCountsAsFailed) {
  Rig r;
  const std::string report = "{\"neighbors\":[]}";
  char why[kReasonCap] = {0};
  r.startSlot1();  // connecting, not connected
  EXPECT_EQ(Connections::ReportOffer::NoSlot, r.link.offerNeighbours(report.c_str(), report.size(), why, sizeof why));
  EXPECT_NE(std::string::npos, std::string(why).find("no connected slot")) << why;

  r.client[0].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(0));
  r.client[0].outbox = 50;  // not drained: the hand-over waits
  EXPECT_EQ(Connections::ReportOffer::Queued, r.link.offerNeighbours(report.c_str(), report.size(), why, sizeof why));
  r.tick();
  EXPECT_EQ(1, r.link.neighboursPending());
  r.client[0].drop();
  r.tick();
  EXPECT_EQ(SlotState::BackingOff, r.state(0));
  EXPECT_EQ(0, r.link.neighboursPending());
  EXPECT_EQ(0, r.link.neighboursTaken());
  EXPECT_EQ(1, r.link.neighboursFailed());
  EXPECT_EQ(0, neighboursPublished(r.client[0]));
}

TEST(Neighbours, ASlotWhoseTemplateHasNoTypeGetsNoReport) {
  // A custom template without {type} would put the report on the packets topic: that slot is
  // skipped (the task's out-of-scope line), and alone it is "no slot".
  Rig r;
  r.settings.slot[0].preset = "custom";
  r.settings.slot[0].server = "wss://broker.example.org:443/mqtt";
  r.settings.slot[0].audience = "broker.example.org";
  r.settings.slot[0].topic = "mine/{device}";
  r.connectSlot1();
  const std::string report = "{\"neighbors\":[]}";
  char why[kReasonCap] = {0};
  EXPECT_EQ(Connections::ReportOffer::NoSlot, r.link.offerNeighbours(report.c_str(), report.size(), why, sizeof why));
  r.tick();
  EXPECT_EQ(0, neighboursPublished(r.client[0]));
  ASSERT_EQ(1u, r.client[0].published.size()) << "the status still went, to the one topic there is";
  EXPECT_EQ("mine/" + r.pubHex, r.client[0].published[0].topic);
  EXPECT_NE(std::string::npos, r.client[0].published[0].payload.find("\"status\":\"online\""));
}

// ---- the node's own advert (task p1.24-76) -------------------------------------------------------

TEST(Advert, WithEitherKeyUnsetNothingIsPublishedThatWasNotPublishedBefore) {
  // The default of every test in this file: no position, so no advert, and the slot's messages
  // are byte for byte the ones it sent before any of this existed.
  Rig r;
  r.connectSlot1();
  EXPECT_EQ(0, r.client[0].advertsPublished());
  ASSERT_EQ(1u, r.client[0].published.size()) << "the status at connect, and nothing else";
  const std::string one = r.packetMessage(1);
  r.link.onPacketMessage(one.c_str(), one.size());
  r.tick();
  EXPECT_EQ(2u, r.client[0].published.size());
  EXPECT_EQ(0, r.client[0].advertsPublished());
  // Two hundred passes of the loop over three hours and twenty minutes, and the source was asked
  // once: making an advert signs it with the node's key, so it is never built on a pass that
  // would throw it away.
  for (int i = 0; i < 200; i++) r.tick(60 * 1000);
  EXPECT_EQ(0, r.client[0].advertsPublished());
  EXPECT_EQ(1, r.advert.asked) << "once at connect, and not again before the interval is up";
  const Connections::AdvertStats a = r.link.advertStats();
  EXPECT_EQ(0u, a.published);
  EXPECT_EQ(0u, a.lastEpoch);
}

TEST(Advert, WithAPositionSetItGoesToEachConnectedSlotAfterTheStatusAtConnect) {
  Rig r;
  r.advert.hasPosition = true;
  r.settings.slot[1].preset = "meshmapper";
  r.connectSlot1();
  // The status first, then the advert: a broker sees the node before it sees the node's advert.
  ASSERT_EQ(2u, r.client[0].published.size());
  EXPECT_NE(std::string::npos, r.client[0].published[0].payload.find("\"status\":\"online\""));
  const Published& adv = r.client[0].published[1];
  EXPECT_EQ("meshcore/AAR/" + r.pubHex + "/packets", adv.topic) << "the packets topic";
  EXPECT_EQ(0, adv.qos) << "a packet message's QoS (MQTTBridge.cpp:4263)";
  EXPECT_FALSE(adv.retain) << "a packet message is never retained";
  EXPECT_NE(std::string::npos, adv.payload.find("\"direction\":\"tx\""));
  EXPECT_NE(std::string::npos, adv.payload.find("\"route\":\"F\"")) << "a flood advert";
  EXPECT_NE(std::string::npos, adv.payload.find("\"packet_type\":\"4\"")) << "PAYLOAD_TYPE_ADVERT";
  EXPECT_NE(std::string::npos, adv.payload.find("\"origin_id\":\"" + r.pubHex + "\""));
  EXPECT_EQ(std::string::npos, adv.payload.find("SNR"));
  EXPECT_EQ(std::string::npos, adv.payload.find("RSSI"));
  EXPECT_EQ(std::string::npos, adv.payload.find("score"));
  EXPECT_EQ(1, r.client[0].advertsPublished());

  // The second slot's own connect brings its own: each connected slot is sent one.
  r.tick(kHeapRecheckMs);
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(1));
  r.client[1].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(1));
  EXPECT_EQ(1, r.client[1].advertsPublished());
  EXPECT_EQ(1, r.client[0].advertsPublished()) << "slot 1 is not sent another for slot 2's connect";
  const Connections::AdvertStats a = r.link.advertStats();
  EXPECT_EQ(2u, a.published);
  EXPECT_EQ(g_epoch, a.lastEpoch);
  EXPECT_TRUE(a.scheduled);
  // And it is counted as published on the slot, like every other message the broker took.
  EXPECT_EQ(2u, r.link.view(0).stats.published);
  EXPECT_NE(std::string::npos, logText().find("the node's own advert"));
  // Nothing of the position is in the line that says so, and nothing of the advert's bytes.
  EXPECT_EQ(std::string::npos, logText().find("56.16"));
  EXPECT_EQ(std::string::npos, logText().find("\"direction\""));
}

TEST(Advert, ItGoesAgainEveryTwelveHoursAndNotBefore) {
  Rig r;
  r.advert.hasPosition = true;
  r.connectSlot1();
  ASSERT_EQ(1, r.client[0].advertsPublished());
  // Eleven hours and fifty-nine minutes later: still one. (`tick(ms)` runs a pass and *then*
  // moves the clock, so the pass that reads the new time is the next one.)
  r.tick(11 * 60 * 60 * 1000);
  r.tick(59 * 60 * 1000);
  r.tick();
  EXPECT_EQ(1, r.client[0].advertsPublished()) << "11h 59m";
  r.tick(2 * 60 * 1000);
  r.tick();
  EXPECT_EQ(2, r.client[0].advertsPublished()) << "12 h";
  // The second one is a new advert and not the first one again: its timestamp has moved, and its
  // signature with it.
  const Published* second = r.client[0].lastAdvert();
  ASSERT_NE(nullptr, second);
  EXPECT_NE(r.client[0].published[1].payload, second->payload);
  // ...and then nothing again for another eleven hours. (Twelve more would cross the token's own
  // renewal at 23h55m, which opens a new session and sends an advert with it.)
  r.tick(11 * 60 * 60 * 1000);
  r.tick();
  EXPECT_EQ(2, r.client[0].advertsPublished());
  EXPECT_EQ(0u, r.link.view(0).stats.renewals);
}

TEST(Advert, APositionOrANameThatChangesSendsOneAtOnce) {
  Rig r;
  r.advert.hasPosition = true;
  r.connectSlot1();
  ASSERT_EQ(1, r.client[0].advertsPublished());
  r.tick(60 * 1000);
  r.tick();
  EXPECT_EQ(1, r.client[0].advertsPublished());
  // What the board does when `set lat`, `set lon` or `set mqtt.origin` is typed
  // (src/observer/Observer.cpp's reconfigure): the slot keeps its session and is sent one now.
  r.advert.latMicro = 57000000;
  r.link.advertNow();
  r.tick();
  EXPECT_EQ(2, r.client[0].advertsPublished());
  EXPECT_EQ(1u, r.link.view(0).stats.connects) << "the session was not restarted for it";
  // And the twelve hours start again from the one that just went.
  r.tick(11 * 60 * 60 * 1000);
  r.tick();
  EXPECT_EQ(2, r.client[0].advertsPublished());
  r.tick(2 * 60 * 60 * 1000);
  r.tick();
  EXPECT_EQ(3, r.client[0].advertsPublished());
}

TEST(Advert, AnOutboxWithNoRoomKeepsItAndASlotThatComesBackIsSentOneAgain) {
  Rig r;
  r.advert.hasPosition = true;
  r.connectSlot1();
  ASSERT_EQ(1, r.client[0].advertsPublished());
  // A slot that loses its connection and gets it back is sent one again: a new session, and the
  // broker it signed in to again has not seen this one.
  r.client[0].drop();
  r.tick();
  ASSERT_EQ(SlotState::BackingOff, r.state(0));
  r.tick(jittered(kFirstBackoffMs) + 1);
  r.tick();
  ASSERT_EQ(SlotState::Connecting, r.state(0));
  r.client[0].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(0));
  EXPECT_EQ(2, r.client[0].advertsPublished());

  // An outbox with no room: the advert waits rather than being thrown away.
  r.advert.latMicro = 57000000;
  r.link.advertNow();
  r.client[0].outbox = kOutboxBytes;
  r.tick();
  EXPECT_EQ(2, r.client[0].advertsPublished());
  r.client[0].outbox = 0;
  r.tick();
  EXPECT_EQ(3, r.client[0].advertsPublished());
}

TEST(Advert, AStatusTheClientWouldNotTakeKeepsTheAdvertWaitingWithIt) {
  // The task's order is the status and *then* the advert, so a broker never sees the advert of a
  // node it has not been told about in this session.
  Rig r;
  r.advert.hasPosition = true;
  r.startSlot1();
  r.client[0].acceptPublish = false;
  r.client[0].accept();
  r.tick();
  ASSERT_EQ(SlotState::Connected, r.state(0));
  EXPECT_EQ(0u, r.client[0].published.size()) << "the client took neither";
  r.client[0].acceptPublish = true;
  r.tick();
  ASSERT_EQ(2u, r.client[0].published.size());
  EXPECT_NE(std::string::npos, r.client[0].published[0].payload.find("\"status\":\"online\"")) << "the status first";
  EXPECT_EQ(1, r.client[0].advertsPublished());
}

TEST(Advert, ASlotWhoseTemplateHasNoTypeIsSentItOnTheOneTopicItHas) {
  // Unlike the neighbours report, an advert *is* a packet message: the one topic such a template
  // has is the topic it belongs on, and `direction` is what tells it from a received frame.
  Rig r;
  r.advert.hasPosition = true;
  r.settings.slot[0].preset = "custom";
  r.settings.slot[0].server = "wss://broker.example.org:443/mqtt";
  r.settings.slot[0].audience = "broker.example.org";
  r.settings.slot[0].topic = "mine/{device}";
  r.connectSlot1();
  ASSERT_EQ(2u, r.client[0].published.size());
  EXPECT_EQ(1, r.client[0].advertsPublished());
  EXPECT_EQ("mine/" + r.pubHex, r.client[0].published[1].topic);
}

TEST(Advert, NoSourceAtAllPublishesNone) {
  // A board that never set one - and the proof that the source is the only way an advert can be
  // made here: nothing else in this file can build one.
  Rig r;
  r.advert.hasPosition = true;
  r.link.setAdvertSource(nullptr);
  r.connectSlot1();
  r.tick(13 * 60 * 60 * 1000);
  r.tick();
  EXPECT_EQ(0, r.client[0].advertsPublished());
  EXPECT_EQ(0, r.advert.asked);
  EXPECT_FALSE(r.link.advertStats().scheduled) << "nothing is scheduled where nothing is made";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
