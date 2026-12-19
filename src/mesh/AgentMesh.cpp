#include "AgentMesh.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>

#include <agent/Envelopes.h>
#include <agent/Log.h>

namespace mm {

namespace {

bool elapsed(uint32_t now, uint32_t deadline) { return static_cast<int32_t>(now - deadline) >= 0; }

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

const char kHex[] = "0123456789abcdef";

// A frame as hex for the console, bounded: a packet is at most 255 bytes on the wire and this
// prints what fits in one line's worth of buffer.
void hexLine(const uint8_t* bytes, size_t len, char* out, size_t cap) {
  size_t n = 0;
  for (size_t i = 0; i < len && n + 3 < cap; i++) {
    out[n++] = kHex[bytes[i] >> 4];
    out[n++] = kHex[bytes[i] & 0x0F];
  }
  out[n] = '\0';
}

}  // namespace

const char* AgentMesh::payloadTypeName(uint8_t type) {
  switch (type) {
    case PAYLOAD_TYPE_REQ: return "req";
    case PAYLOAD_TYPE_RESPONSE: return "response";
    case PAYLOAD_TYPE_TXT_MSG: return "txt";
    case PAYLOAD_TYPE_ACK: return "ack";
    case PAYLOAD_TYPE_ADVERT: return "advert";
    case PAYLOAD_TYPE_GRP_TXT: return "grp-txt";
    case PAYLOAD_TYPE_GRP_DATA: return "grp-data";
    case PAYLOAD_TYPE_ANON_REQ: return "anon-req";
    case PAYLOAD_TYPE_PATH: return "path";
    case PAYLOAD_TYPE_TRACE: return "trace";
    case PAYLOAD_TYPE_MULTIPART: return "multipart";
    case PAYLOAD_TYPE_CONTROL: return "control";
    case PAYLOAD_TYPE_RAW_CUSTOM: return "raw";
    default: return "other";
  }
}

void AgentMesh::noteRssi(const mesh::Packet* pkt, float rssi) {
  for (int i = 0; i < kRssiNotes; i++) {
    if (rssiNotes_[i].pkt == pkt) {  // a pooled packet reused: this is the new frame's number
      rssiNotes_[i].rssi = rssi;
      return;
    }
  }
  rssiNotes_[rssiNext_].pkt = pkt;
  rssiNotes_[rssiNext_].rssi = rssi;
  rssiNext_ = (rssiNext_ + 1) % kRssiNotes;
}

bool AgentMesh::takeRssi(const mesh::Packet* pkt, float& rssi) {
  for (int i = 0; i < kRssiNotes; i++) {
    if (rssiNotes_[i].pkt == pkt) {
      rssi = rssiNotes_[i].rssi;
      rssiNotes_[i].pkt = nullptr;
      return true;
    }
  }
  return false;
}

void AgentMesh::logFrame(const char* direction, const mesh::Packet* pkt, bool withHex, size_t clearBytes) {
  if (!frameLog_) return;
  const uint8_t type = pkt->getPayloadType();
  const char* route = pkt->isRouteFlood() ? "flood" : (pkt->isRouteDirect() ? "direct" : "other");
  if (!withHex) {
    LOG_I("frame %s %s %s hops=%u len=%u snr=%.2f", direction, payloadTypeName(type), route,
          static_cast<unsigned>(pkt->getPathHashCount()), static_cast<unsigned>(pkt->payload_len),
          static_cast<double>(pkt->getSNR()));
    return;
  }
  // The frame as hex, both directions, for the raw-exchange log - the board's version of the
  // .NET agent's --log-frames. What is never printed: an advert's bytes (a stranger's name is
  // in them, and `mesh` is where a person reads one) and the mesh's own chat. A login that
  // carries a password, a `password` line and the reply that echoes it are printed with their
  // encrypted bodies as one `*` per byte (agent/Credentials.h): the ACL login's body is our key
  // and a timestamp and is printed whole.
  char payload[2 * MAX_PACKET_PAYLOAD + 1];
  char path[2 * MAX_PATH_SIZE + 1];
  if (clearBytes > 0) {
    redactPayloadHex(pkt->payload, pkt->payload_len, clearBytes, payload, sizeof payload);
  } else {
    hexLine(pkt->payload, pkt->payload_len, payload, sizeof payload);
  }
  hexLine(pkt->path, pkt->getPathByteLen(), path, sizeof path);
  LOG_I("frame %s %s %s hdr=%02x path=%s payload=%s", direction, payloadTypeName(type), route,
        static_cast<unsigned>(pkt->header), path[0] != '\0' ? path : "-", payload);
}

void AgentMesh::remember(const HeardAdvert& advert) {
  for (int i = kRecent - 1; i > 0; i--) recent_[i] = recent_[i - 1];
  recent_[0] = advert;
  if (recentCount_ < kRecent) recentCount_++;
}

void AgentMesh::logRxRaw(float snr, float rssi, const uint8_t raw[], int len) {
  // The bytes as the radio received them, kept for the observer until logRx says the dispatcher
  // accepted the frame (RxFrame in AgentMesh.h). Nothing of them is printed: the frame log is
  // logFrame's and prints a job's frames only.
  rawStashed_ = false;
  if (tap_ == nullptr || raw == nullptr || len <= 0 || len > static_cast<int>(sizeof rawStash_)) return;
  std::memcpy(rawStash_, raw, static_cast<size_t>(len));
  rawStashLen_ = len;
  rawStashSnr_ = snr;
  rawStashRssi_ = rssi;
  rawStashed_ = true;
}

void AgentMesh::logRx(mesh::Packet* pkt, int, float score) {
  // The one moment the radio's "last RSSI" still belongs to this packet: a flood frame can wait
  // in the inbound queue for up to a second before onRecvPacket sees it (Dispatcher::checkRecv).
  noteRssi(pkt, _radio->getLastRSSI());

  // And the one moment the stashed bytes and this packet are known to be the same frame.
  if (tap_ != nullptr && rawStashed_) {
    RxFrame frame;
    frame.raw = rawStash_;
    frame.len = rawStashLen_;
    frame.snr = rawStashSnr_;
    frame.rssi = rawStashRssi_;
    frame.score = score;
    pkt->calculatePacketHash(frame.hash);
    tap_->onRxFrame(frame);
  }
  rawStashed_ = false;
}

mesh::DispatcherAction AgentMesh::onRecvPacket(mesh::Packet* pkt) {
  const uint8_t type = pkt->getPayloadType();
  counters_.rx++;
  counters_.rxByType[type & 0x0F]++;

  hasRssi_ = takeRssi(pkt, rssiDbm_);

  // **Was this a packet of ours, one hop further on?** (task p1.34-99) Here, before anything is
  // released or dispatched, because this is where every frame that parsed passes - a relayed copy
  // of ours is addressed to the repeater and not to this board, so nothing below would ever look
  // at it. It counts nothing and changes nothing: it notes that the first hop was heard.
  noteRelayOf(pkt);

  // An advert's bytes carry a name somebody else chose; the chat's bytes are other people's
  // conversation. Neither is printed as hex, whatever `log.frames` says. A TXT_MSG is a job's
  // frame only while a CLI reply is awaited - it is then the repeater's answer to us - and a
  // stranger's message at every other moment.
  const bool textAwaited = awaiting_ == Awaiting::Text;
  const bool jobFrame = type == PAYLOAD_TYPE_RESPONSE || type == PAYLOAD_TYPE_PATH || type == PAYLOAD_TYPE_TRACE ||
                        (type == PAYLOAD_TYPE_TXT_MSG && textAwaited);
  // The reply to a `password` line echoes the value: on the air it is ciphertext, and it is
  // printed as the .NET agent prints it, its code and stars.
  const bool sensitive = type == PAYLOAD_TYPE_TXT_MSG && textAwaited && sensitiveAwait_;
  logFrame("rx", pkt, jobFrame && waiting_, sensitive ? kDatagramClearBytes : 0);

  // Everything but an advert - and, while a job is waiting for its reply, a RESPONSE, a PATH, a
  // TRACE or the awaited TXT_MSG - is counted and released here, before MeshCore's own dispatch:
  // no payload is decrypted, no shared secret is calculated, and there is no branch left that
  // could compose a reply. What does go on to Mesh::onRecvPacket gets its signature check, its
  // replay check and its de-duplication for free, and is decrypted only when its source hash is
  // the peer of the job (searchPeersByHash).
  if (type == PAYLOAD_TYPE_ADVERT) return mesh::Mesh::onRecvPacket(pkt);
  if (jobFrame && waiting_ && peerSet_) return mesh::Mesh::onRecvPacket(pkt);
  // A control frame while this board's own node discovery is open (task p1.8-33): plaintext,
  // zero hop, and read by onControlDataRecv alone - Mesh::onRecvPacket's control arm releases
  // it afterwards whatever it was (Mesh.cpp:70-76). At any other time it is released here.
  if (type == PAYLOAD_TYPE_CONTROL && discoverTag_ != 0 && !elapsed(millis(), discoverUntil_)) return mesh::Mesh::onRecvPacket(pkt);
  return ACTION_RELEASE;
}

void AgentMesh::onControlDataRecv(mesh::Packet* pkt) {
  if (table_ == nullptr || discoverTag_ == 0) return;
  uint8_t key[observer::kNeighbourKeyLen];
  if (!observer::readDiscoveryResponse(pkt->payload, pkt->payload_len, discoverTag_, key)) return;
  if (std::memcmp(key, self_id.pub_key, PUB_KEY_SIZE) == 0) return;  // our own, echoed
  discoveryResponses_++;
  table_->put(key, static_cast<int8_t>(pkt->getSNR() * 4.0f), hasRssi_ ? static_cast<int16_t>(rssiDbm_) : kNoRssi, millis());
  char hex[16];
  mesh::Utils::toHex(hex, key, 4);
  LOG_D("neighbours: %s answered the node discovery, snr %.2f", hex, static_cast<double>(pkt->getSNR()));
}

void AgentMesh::onAdvertRecv(mesh::Packet* pkt, const mesh::Identity& id, uint32_t, const uint8_t* app_data,
                             size_t app_data_len) {
  AdvertDataParser parser(app_data, static_cast<uint8_t>(app_data_len));
  if (!parser.isValid()) {
    counters_.advertsDropped++;
    LOG_D("advert: app_data did not decode (%u bytes); counted and dropped", static_cast<unsigned>(app_data_len));
    return;
  }

  HeardAdvert heard;
  std::memcpy(heard.publicKey, id.pub_key, kPublicKeyLen);
  heard.heardAtMillis = millis();

  heard.pathHashSize = pkt->getPathHashSize();
  heard.hops = pkt->getPathHashCount();
  size_t bytes = pkt->getPathByteLen();
  if (bytes > kMaxObservationPathBytes) bytes = kMaxObservationPathBytes;
  std::memcpy(heard.pathBytes, pkt->path, bytes);
  heard.pathByteLen = static_cast<uint8_t>(bytes);

  heard.snrQ4 = static_cast<int8_t>(pkt->getSNR() * 4.0f);
  heard.rssi = hasRssi_ ? static_cast<int16_t>(rssiDbm_) : kNoRssi;

  heard.advType = parser.getType();
  if (parser.hasLatLon() && (parser.getIntLat() != 0 || parser.getIntLon() != 0)) {
    heard.hasPosition = true;
    heard.latE6 = parser.getIntLat();
    heard.lonE6 = parser.getIntLon();
  }
  if (parser.hasName()) {
    // A name is whatever a stranger put in an advert: bounded, and cut at the last byte that
    // still makes well-formed UTF-8, because a JSON string is made of those.
    const size_t n = validUtf8PrefixLength(parser.getName(), kMaxObservationNameLen);
    std::memcpy(heard.name, parser.getName(), n);
    heard.name[n] = '\0';
  }

  counters_.adverts++;
  remember(heard);
  if (ring_ != nullptr) ring_->push(heard);
  // A repeater heard at zero hops is a neighbour (task p1.8-33; the rule is the table's).
  if (table_ != nullptr) table_->offer(heard.publicKey, heard.advType, heard.hops, heard.snrQ4, heard.rssi, heard.heardAtMillis);

  // The key, not the name: `mesh` on the console is where a name is read, once, by a person.
  char key[16];
  mesh::Utils::toHex(key, heard.publicKey, 4);
  const char* role = roleName(heard.advType);
  LOG_D("advert: %s, %s, hops %u, snr %.2f; %u waiting to be posted", key, role != nullptr ? role : "unknown",
        static_cast<unsigned>(heard.hops), static_cast<double>(heard.snrQ4) / 4.0,
        static_cast<unsigned>(ring_ != nullptr ? ring_->size() : 0));
}

// ------------------------------------------------------------------ a job's exchanges

bool AgentMesh::beginJob(const char* publicKeyHex, const uint8_t* pathHashes, uint8_t hopCount, uint8_t hashSize) {
  endJob();
  if (publicKeyHex == nullptr) return false;
  uint8_t key[PUB_KEY_SIZE];
  for (int i = 0; i < PUB_KEY_SIZE; i++) {
    const int hi = hexValue(publicKeyHex[i * 2]);
    const int lo = hexValue(publicKeyHex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    key[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  peer_ = mesh::Identity(key);
  peerSet_ = true;

  if (pathHashes != nullptr && hopCount > 0 && hashSize >= 1 && hashSize <= 3 &&
      static_cast<size_t>(hopCount) * hashSize <= MAX_PATH_SIZE && hopCount <= 63) {
    std::memcpy(outPath_, pathHashes, static_cast<size_t>(hopCount) * hashSize);
    outPathLen_ = static_cast<uint8_t>(((hashSize - 1) << 6) | hopCount);
    haveOutPath_ = true;
  }
  return true;
}

void AgentMesh::setDirectPath() {
  if (!peerSet_) return;
  outPathLen_ = 0;
  haveOutPath_ = true;
}

void AgentMesh::forgetPath() {
  haveOutPath_ = false;
  outPathLen_ = 0;
}

void AgentMesh::endJob() {
  peerSet_ = false;
  haveOutPath_ = false;
  outPathLen_ = 0;
  // The way home is one job's (task p1.34-98): what a flood proved is proved for the exchange it
  // came out of, and the claim names its own for each job it names one in.
  homePathLen_ = 0;
  homeFrom_ = WayHome::Reversed;
  std::memset(homePath_, 0, sizeof homePath_);
  waiting_ = false;
  waitingFor_ = 0;
  awaiting_ = Awaiting::None;
  sensitiveAwait_ = false;
  reply_ = MeshReply();
  // **And the relay listener** (task p1.34-99): a frame carrying a packet of the job that has just
  // ended is no evidence about the next one, and a board between jobs hashes nothing because no
  // slot is armed.
  for (RelayWatch& watch : relayWatch_) watch = RelayWatch();
  // The ECDH secret is the one thing here that is worth wiping rather than dropping.
  volatile uint8_t* p = peerSecret_;
  for (size_t i = 0; i < sizeof peerSecret_; i++) p[i] = 0;
  haveSecret_ = false;
}

int AgentMesh::describePath(char hops[][8], int max) const {
  if (!haveOutPath_) return 0;
  const int size = (outPathLen_ >> 6) + 1;
  int count = outPathLen_ & 63;
  if (count > max) count = max;
  for (int i = 0; i < count; i++) {
    mesh::Utils::toHex(hops[i], &outPath_[i * size], static_cast<uint8_t>(size));
  }
  return count;
}

// ------------------------------------------------ the way home a flood proved (task p1.34-98)

int AgentMesh::describeWayHome(char hops[][8], int max) const {
  if (homeFrom_ == WayHome::Reversed) return 0;
  const int size = (homePathLen_ >> 6) + 1;
  int count = homePathLen_ & 63;
  if (count > max) count = max;
  for (int i = 0; i < count; i++) {
    mesh::Utils::toHex(hops[i], &homePath_[i * size], static_cast<uint8_t>(size));
  }
  return count;
}

void AgentMesh::setClaimWayHome(const uint8_t* hashes, uint8_t hopCount, uint8_t hashSize) {
  if (hashes == nullptr || hashSize < 1 || hashSize > 3 || hopCount > 63) return;
  if (static_cast<size_t>(hopCount) * hashSize > sizeof homePath_) return;
  // A claim's way home is **told** and not proved, so a flooded reply of this job replaces it
  // (onPeerPathRecv below) and never the other way round.
  std::memcpy(homePath_, hashes, static_cast<size_t>(hopCount) * hashSize);
  homePathLen_ = static_cast<uint8_t>(((hashSize - 1) << 6) | hopCount);
  homeFrom_ = WayHome::Claim;
}

// ------------------------------------------------------------------ the way back (task p1.21-71)

uint32_t AgentMesh::clearMsFor(int bytes, uint8_t hops) {
  const uint32_t air = static_cast<uint32_t>(_radio->getEstAirtimeFor(bytes));
  const uint32_t perHop = air + (air * kHopDelayNumerator) / kHopDelayDenominator;
  return air + static_cast<uint32_t>(hops) * perHop;
}

// **The way back: this job's path, reversed.**
//
// A direct packet is routed by the **front** of its path - `self_id.isHashMatch(pkt->path, ...)`
// and then `removeSelfFromPath`, which shifts the rest forward (src/Mesh.cpp:88-105 at a2921870)
// - so the first hash of a path is the next hop and the order is the order of travel. A **flood**
// appends each repeater's hash at the **end** (`routeRecvPacket`, same file 344-356), so the path
// a flood accumulates from A to B is the hops in the order it travelled them. Those two together
// are why a repeater can store what a flooded request arrived with and answer along it
// (`createPathReturn(sender, secret, packet->path, packet->path_len, ...)`,
// examples/simple_repeater/MyMesh.cpp:732-734) - and why the way **out** read backwards is the
// way **home** read forwards.
//
// So the hops go out in the opposite order, at the width the path carried. A path of **no hops**
// is the empty path, which `Packet::copyPath(client->out_path, path, 0)` stores as an
// `out_path_len` of 0 - not OUT_PATH_UNKNOWN (0xFF) - so the repeater then answers that client
// direct with no hops at all, which is what a pair that hears each other needs.
//
// The packet is MeshCore's own reciprocal path return, made exactly as `Mesh::onRecvPacket` makes
// one for a client's flood (src/Mesh.cpp:174-178): `createPathReturn` to the peer, the path as
// its payload and no extra payload - the five bytes `createPathReturn` appends in its place are a
// dummy type and four random ones, which is all that keeps two such packets' hashes apart - sent
// **direct** along the path this job holds.
IMesh::WayBack AgentMesh::tellTheWayBack() {
  WayBack out;
  // No peer, or no path to tell one along: a flooded send is preceded by nothing.
  if (!peerSet_ || !haveOutPath_) return out;
  // The path the **frame** travels, which is this job's own out path whatever it carries.
  const uint8_t size = static_cast<uint8_t>((outPathLen_ >> 6) + 1);
  const uint8_t hops = static_cast<uint8_t>(outPathLen_ & 63);
  if (static_cast<size_t>(hops) * size > MAX_PATH_SIZE) return out;

  // **And the path it carries** (task p1.34-98). A way home a flood proved, or one a claim named,
  // is told **as it is** - it is already in the order a repeater sends along, and reversing it
  // would name the way out a second time. Only where there is none is the way out read backwards,
  // which is what this told before this task.
  uint8_t back[MAX_PATH_SIZE] = {0};
  uint8_t backLen = 0;
  if (homeFrom_ != WayHome::Reversed) {
    const uint8_t homeSize = static_cast<uint8_t>((homePathLen_ >> 6) + 1);
    const uint8_t homeHops = static_cast<uint8_t>(homePathLen_ & 63);
    if (homeSize < kFloodPathHashSize) {
      // **D-33.** One byte is shared by many repeaters, so a path of one-byte hashes is kept as
      // evidence and sent along by nothing - a pin included. The way out reversed goes instead
      // and the job's log says why.
      out.narrowHomeIgnored = true;
    } else if (static_cast<size_t>(homeHops) * homeSize <= sizeof back) {
      std::memcpy(back, homePath_, static_cast<size_t>(homeHops) * homeSize);
      backLen = homePathLen_;
      out.from = homeFrom_;
    }
  }
  if (out.from == WayHome::Reversed) {
    if (static_cast<size_t>(hops) * size > sizeof back) return out;
    for (uint8_t i = 0; i < hops; i++) {
      std::memcpy(&back[i * size], &outPath_[(hops - 1 - i) * size], size);
    }
    backLen = outPathLen_;
  }

  mesh::Packet* pkt = createPathReturn(peer_, sharedSecret(), back, backLen, 0, nullptr, 0);
  if (pkt == nullptr) {
    out.how = WayBack::How::Failed;
    return out;
  }
  // The frame as it goes on the air: the header and the `path_len` byte, the path `sendDirect`
  // is about to write into it, and the payload. **Not `getRawLength()`**, which cannot be read
  // before `sendDirect`: the route bits are still 0 there, which `Packet::hasTransportCodes`
  // reads as a transport flood and counts four bytes a direct frame does not carry. The hops to
  // clear are the frame's own - this job's path - and not the ones it names.
  const int bytes = 2 + static_cast<int>(hops) * static_cast<int>(size) + static_cast<int>(pkt->payload_len);
  out.hops = static_cast<uint8_t>(backLen & 63);
  // What the caller remembers this repeater was told (`WayBack::path`), which is the way back's
  // own bytes and not the frame's: `kWayBackPathBytes` of them, the widest path a claim can carry
  // - a longer one is compared by its first bytes, exactly as `WayBackTold::samePathAs` does.
  out.pathLen = backLen;
  size_t carried = static_cast<size_t>(backLen & 63) * static_cast<size_t>((backLen >> 6) + 1);
  if (carried > sizeof out.path) carried = sizeof out.path;
  std::memcpy(out.path, back, carried);
  out.clearMs = clearMsFor(bytes, hops);
  // Through `dispatch`, so the frame is logged like any other; `haveOutPath_` holds, so it goes
  // direct along the path and never floods. It arms the **way back's** relay slot and not the
  // command's (task p1.34-99): the send that follows it takes the other one, and the pair is what
  // one exchange of this library puts on the air.
  if (dispatch(pkt, 0, AirSend::WayBack) != SendResult::Direct) {
    out.how = WayBack::How::Failed;
    return out;
  }
  out.how = WayBack::How::Told;
  LOG_D("mesh: the way back told: %u hop(s) %s, %lu ms to clear them", static_cast<unsigned>(out.hops),
        wayHomeName(out.from), static_cast<unsigned long>(out.clearMs));
  return out;
}

const uint8_t* AgentMesh::sharedSecret() {
  if (!haveSecret_) {
    self_id.calcSharedSecret(peerSecret_, peer_);
    haveSecret_ = true;
  }
  return peerSecret_;
}

void AgentMesh::setFloodScope(const char* value) {
  // The caller may be handing back this object's own buffer (the constructor does), so the value
  // is read into a local before the member is written.
  const bool named = isFloodScopeValue(value) && !floodScopeIsUnscoped(value);
  const char* from = named ? floodScopeBareName(value) : kFloodScopeUnscoped;
  char taken[kRegionNameCap + 2] = {0};
  size_t n = 0;
  while (from[n] != 0 && n + 1 < sizeof taken) {
    taken[n] = from[n];
    n++;
  }
  taken[n] = 0;
  std::memcpy(floodScope_, taken, n + 1);
  floodScopeUnscoped_ = floodScopeIsUnscoped(floodScope_);
  if (floodScopeUnscoped_) {
    std::memset(floodScopeKey_, 0, sizeof floodScopeKey_);
  } else {
    floodScopeKey(floodScope_, floodScopeKey_);
  }
}

bool AgentMesh::scopeTheNextFloodAs(const char* region) {
  // Whatever the answer, nothing is named after this call but what it names itself: a second ask
  // replaces the first and a refusal leaves none.
  haveNamedFloodScope_ = false;
  if (region == nullptr) return true;  // the name is dropped; there was nothing to send in it
  // The same rule `set flood.scope` is held to (mesh/TransportScope.h), less the one word that is
  // not a region: `*` is *no transport code at all*, and a job that asked for a region did not
  // ask for that. A private `$name` is refused there, because its key is in the node's own
  // keystore and cannot be derived.
  if (!isFloodScopeValue(region) || floodScopeIsUnscoped(region)) return false;
  floodScopeKey(floodScopeBareName(region), namedFloodScopeKey_);
  haveNamedFloodScope_ = true;
  return true;
}

void AgentMesh::describeFloodScope(char* out, size_t cap) const {
  if (floodScopeUnscoped_) {
    std::snprintf(out, cap, "* : every flood goes out with no transport code at all");
    return;
  }
  char hex[2 * kTransportKeyBytes + 1];
  mesh::Utils::toHex(hex, floodScopeKey_, kTransportKeyBytes);
  std::snprintf(out, cap,
                "%s: key %s (sha-256 of \"#%s\", first %u bytes; public by construction), example payload -> "
                "transport code 0x%04x",
                floodScope_, hex, floodScope_, static_cast<unsigned>(kTransportKeyBytes),
                exampleTransportCode(floodScopeKey_));
}

SendResult AgentMesh::floodOut(mesh::Packet* pkt) {
  // **The region one job named, taken here and forgotten here** (scopeTheNextFloodAs, task
  // p1.29-86): the name is for this flood, so it goes before the packet does and whatever the
  // send comes to. A named scope is scoped however `floodMode_` and this board's own
  // `flood.scope` stand - those two are about this board's floods, and this one is a survey's.
  const bool named = haveNamedFloodScope_;
  haveNamedFloodScope_ = false;
  if (!named && (floodScopeUnscoped_ || floodMode_ == FloodMode::Unscoped)) {
    sendFlood(pkt, 0, kFloodPathHashSize);
    return SendResult::Flood;
  }
  // The companion's `sendFloodScoped`: code 0 is the scope's code over this packet, code 1 is
  // left 0 (upstream's own REVISIT - the sender's return region is not expressed yet).
  const uint8_t* key = named ? namedFloodScopeKey_ : floodScopeKey_;
  uint16_t codes[2];
  codes[0] = transportCodeFor(key, pkt->getPayloadType(), pkt->payload, pkt->payload_len);
  codes[1] = 0;
  sendFlood(pkt, codes, 0, kFloodPathHashSize);
  return SendResult::Flood;
}

SendResult AgentMesh::dispatch(mesh::Packet* pkt, size_t clearBytes, AirSend which) {
  if (pkt == nullptr) return SendResult::Failed;
  logFrame("tx", pkt, true, clearBytes);
  if (haveOutPath_) {
    // **Before it goes**, so that the hash is held even if the first hop relays it before this
    // call returns (task p1.34-99). `sendDirect` writes the path into the packet and nothing of
    // either touches the payload, which is all the hash is taken over.
    watchForRelay(pkt, which);
    sendDirect(pkt, outPath_, outPathLen_);
    return SendResult::Direct;
  }
  return floodOut(pkt);
}

// --------------------------------------- the relay this exit node hears (task p1.34-99)
//
// **A hop relays a packet of ours and this board hears it**, because the hop's radio is the one it
// is in earshot of. The relayed copy is the same packet: `Packet::calculatePacketHash` is a
// SHA-256 over the payload type and the payload (`src/Packet.cpp` ~L41-50 at a2921870), and a hop
// changes neither - it takes its own hash off the front of the path and retransmits the rest. So a
// frame whose hash is one this board has just sent **is** that packet, one hop on.
//
// Evidence and nothing else: nothing of this board waits, retries or fails on it.

void AgentMesh::watchForRelay(const mesh::Packet* pkt, AirSend which) {
  // Only a send that really goes through a hop: a pair of no hops is a direct packet nobody
  // forwards, and a flood never reaches here at all.
  if (pkt == nullptr || (outPathLen_ & 63) == 0) return;
  RelayWatch& watch = relayWatch_[static_cast<int>(which)];
  watch = RelayWatch();
  watch.armed = true;
  watch.payloadLen = pkt->payload_len;
  watch.type = pkt->getPayloadType();
  watch.atMs = millis();
  pkt->calculatePacketHash(watch.hash);
}

void AgentMesh::noteRelayOf(const mesh::Packet* pkt) {
  if (pkt == nullptr) return;
  // The cheap half first, and on every frame: a frame of another type or another payload length is
  // not a packet of ours, and is answered without a hash. Only a frame that could still match any
  // armed slot is hashed, so a board between jobs - and a board whose job is not waiting on a
  // direct send - does no SHA-256 for this at all.
  const uint8_t type = pkt->getPayloadType();
  bool couldMatch = false;
  for (const RelayWatch& watch : relayWatch_) {
    if (watch.armed && !watch.heard && watch.type == type && watch.payloadLen == pkt->payload_len) couldMatch = true;
  }
  if (!couldMatch) return;
  uint8_t hash[MAX_HASH_SIZE];
  pkt->calculatePacketHash(hash);
  for (RelayWatch& watch : relayWatch_) {
    if (!watch.armed || watch.heard) continue;
    if (watch.type != type || watch.payloadLen != pkt->payload_len) continue;
    if (std::memcmp(watch.hash, hash, sizeof hash) != 0) continue;
    // The **first** one only: a packet two hops away is relayed twice and the figure is about the
    // first hop. The window itself is the library's (`JobRunner::noteAir`), which is why what is
    // kept here is how long after the send it came and not a verdict.
    watch.heard = true;
    watch.afterMs = millis() - watch.atMs;
    LOG_D("mesh: the first hop was heard relaying a %s of ours, %lu ms after it went",
          payloadTypeName(type), static_cast<unsigned long>(watch.afterMs));
  }
}

IMesh::RelayHeard AgentMesh::relayHeard(AirSend which) const {
  const RelayWatch& watch = relayWatch_[static_cast<int>(which)];
  RelayHeard out;
  out.listened = watch.armed;
  out.heard = watch.heard;
  out.afterMs = watch.afterMs;
  return out;
}

SendResult AgentMesh::sendLogin(const char* password, uint32_t& tag) {
  if (!peerSet_) return SendResult::Failed;
  // The tag, then the password's bytes - at most fifteen, as BaseChatMesh::sendLogin sends
  // them (src/helpers/BaseChatMesh.cpp:620-639 at a2921870). With no password it is the four
  // bytes of the tag and nothing after them, which is the ACL login: `MyMesh::handleLoginReq`
  // reads data[0] of what follows the timestamp, the datagram's plaintext is zero-padded to a
  // cipher block, so the empty string arrives as the empty string and the repeater answers from
  // its ACL alone (simple_repeater/MyMesh.cpp:90-99). With one, the repeater compares it with
  // its admin and guest passwords and the entry of this key takes the password's level.
  //
  // **A login reply carries no tag of ours** (found by the host harness, task p1.1-08; the same
  // fix is on that branch). `handleRequest` reflects the sender's timestamp back as the reply's
  // first four bytes, but `handleLoginReq` writes the **repeater's** `getCurrentTimeUnique()` there
  // instead (simple_repeater/MyMesh.cpp:129-131 at a2921870). So the timestamp below is what the
  // repeater judges a replay by and nothing else; `tag` is left 0, which is how awaitReply() is
  // told to take the next RESPONSE from this peer whatever its first four bytes - as the .NET
  // agent does, since PUSH_CODE_LOGIN_SUCCESS carries no tag either. Before this, every login
  // reply was dropped for having "another tag" and every job that needed a session was
  // `unreachable` (the first bench: acl.set to a repeater at 11 dB, twice, no reply).
  //
  // **Which is why the library, and not this file, decides what the answer was** (task
  // p1.10-47): awaiting with tag 0 means a late reply to the request before reaches the runner
  // too, and `JobRunner::awaitLoginReply` is where one is dropped and the wait goes on. This
  // mesh hands every response through on a tag-0 wait on purpose - the Walter's `IMesh` does the
  // same, and a rule that lived here would not hold for it.
  uint8_t temp[4 + kMaxPasswordLen];
  tag = 0;
  const uint32_t senderTimestamp = getRTCClock()->getCurrentTimeUnique();
  std::memcpy(temp, &senderTimestamp, 4);
  size_t len = 0;
  if (password != nullptr) {
    while (password[len] != '\0' && len < kMaxPasswordLen) {
      temp[4 + len] = static_cast<uint8_t>(password[len]);
      len++;
    }
  }
  mesh::Packet* pkt = createAnonDatagram(PAYLOAD_TYPE_ANON_REQ, self_id, peer_, sharedSecret(), temp, 4 + len);
  // The one plaintext copy of the password this file ever holds, gone before the packet is on
  // the air; the packet's own body is ciphertext.
  wipeBytes(temp, sizeof temp);
  return dispatch(pkt, len > 0 ? kLoginPayloadClearBytes : 0);
}

SendResult AgentMesh::sendRequest(uint8_t reqType, const uint8_t* data, uint8_t len, uint32_t& tag) {
  if (!peerSet_ || len + 5u > MAX_PACKET_PAYLOAD - 16u) return SendResult::Failed;
  uint8_t temp[MAX_PACKET_PAYLOAD];
  tag = getRTCClock()->getCurrentTimeUnique();
  std::memcpy(temp, &tag, 4);  // the repeater reflects it back as the reply's own tag
  temp[4] = reqType;
  if (len > 0 && data != nullptr) std::memcpy(&temp[5], data, len);
  return dispatch(createDatagram(PAYLOAD_TYPE_REQ, peer_, sharedSecret(), temp, 5u + len));
}

SendResult AgentMesh::sendCli(const char* text, bool sensitive, uint32_t& timestamp) {
  timestamp = 0;
  if (!peerSet_ || text == nullptr) return SendResult::Failed;
  sensitiveAwait_ = sensitive;
  const size_t len = std::strlen(text);
  // Mesh::createDatagram refuses a plaintext past MAX_PACKET_PAYLOAD - MAC - (block - 1).
  if (len == 0 || len + 5u > MAX_PACKET_PAYLOAD - 16u - 15u) return SendResult::Failed;
  // The shape BaseChatMesh::sendMessage gives a CLI line (src/helpers/BaseChatMesh.cpp:485-513
  // at a2921870): the sender timestamp, a flags byte of attempt 0 and TXT_TYPE_CLI_DATA in the
  // upper bits, then the text. The repeater runs it when the timestamp is above the last it saw
  // from this key, answers nothing to an equal one, and drops a lower one as a replay. The
  // timestamp is drawn here, from the one series every tag and every line of this board come
  // from, and handed back to the caller (agent/IMesh.h): a retry calls again and gets a fresh one.
  uint8_t temp[MAX_PACKET_PAYLOAD];
  timestamp = uniqueTime();
  std::memcpy(temp, &timestamp, 4);
  temp[4] = static_cast<uint8_t>(kTxtTypeCliData << 2);
  std::memcpy(&temp[5], text, len);
  mesh::Packet* pkt = createDatagram(PAYLOAD_TYPE_TXT_MSG, peer_, sharedSecret(), temp, 5u + len);
  // A `password` line: the one plaintext copy this file holds is gone before the packet is on
  // the air, and the frame is printed as its two hashes and stars.
  if (sensitive) wipeBytes(temp, sizeof temp);
  return dispatch(pkt, sensitive ? kDatagramClearBytes : 0);
}

SendResult AgentMesh::sendDiscovery(uint32_t& tag) {
  if (!peerSet_) return SendResult::Failed;
  // 'Path Discovery' is just a special case of flood + Telemetry req (the companion's own
  // comment): the telemetry request with the inverse permission mask asking for base telemetry
  // alone, three reserved bytes and four random ones, and the contact's path forced to unknown
  // so that it floods whatever is known. The reply, when a repeater answers one at all, comes
  // back as a returned path and onPeerPathRecv learns it.
  uint8_t temp[4 + 9];
  tag = getRTCClock()->getCurrentTimeUnique();
  std::memcpy(temp, &tag, 4);
  temp[4] = kReqTypeGetTelemetry;
  temp[5] = static_cast<uint8_t>(~0x01u);  // ~TELEM_PERM_BASE
  temp[6] = temp[7] = temp[8] = 0;
  getRNG()->random(&temp[9], 4);
  mesh::Packet* pkt = createDatagram(PAYLOAD_TYPE_REQ, peer_, sharedSecret(), temp, sizeof temp);
  if (pkt == nullptr) return SendResult::Failed;
  logFrame("tx", pkt, true);
  return floodOut(pkt);
}

SendResult AgentMesh::sendTrace(const uint8_t* roundTripHashes, uint8_t hashBytes, uint8_t hashSize, uint32_t& tag) {
  if (roundTripHashes == nullptr || hashBytes == 0) return SendResult::Failed;
  uint8_t flags = 0;
  switch (hashSize) {
    case 1: flags = 0; break;
    case 2: flags = 1; break;
    case 4: flags = 2; break;
    case 8: flags = 3; break;
    default: return SendResult::Failed;  // a three-byte hash has no encoding in a trace packet
  }
  tag = getRTCClock()->getCurrentTimeUnique();
  uint32_t auth = 0;
  getRNG()->random(reinterpret_cast<uint8_t*>(&auth), 4);
  mesh::Packet* pkt = createTrace(tag, auth, flags);
  if (pkt == nullptr) return SendResult::Failed;
  logFrame("tx", pkt, true);
  // A trace is always DIRECT: the path travels in the payload and every hop appends its SNR.
  sendDirect(pkt, roundTripHashes, hashBytes);
  return SendResult::Direct;
}

bool AgentMesh::await(Awaiting what, uint32_t tag, uint32_t timeoutMs, void (*pump)()) {
  reply_ = MeshReply();
  waitingFor_ = tag;
  awaiting_ = what;
  waiting_ = true;
  const uint32_t deadline = millis() + timeoutMs;
  while (!elapsed(millis(), deadline)) {
    loop();
    if (pump != nullptr) pump();
    if (reply_.kind != MeshReply::Kind::None) {
      waiting_ = false;
      awaiting_ = Awaiting::None;
      return true;
    }
    delay(1);
  }
  waiting_ = false;
  awaiting_ = Awaiting::None;
  return false;
}

bool AgentMesh::awaitReply(uint32_t tag, uint32_t timeoutMs, void (*pump)()) {
  return await(Awaiting::Response, tag, timeoutMs, pump);
}

bool AgentMesh::awaitText(uint32_t timeoutMs, void (*pump)()) { return await(Awaiting::Text, 0, timeoutMs, pump); }

int AgentMesh::searchPeersByHash(const uint8_t* hash) {
  // One peer, ever: the repeater of the job in flight. Nobody else's packet is decrypted.
  if (!peerSet_ || !waiting_) return 0;
  return peer_.isHashMatch(hash) ? 1 : 0;
}

void AgentMesh::getPeerSharedSecret(uint8_t* dest_secret, int) { std::memcpy(dest_secret, sharedSecret(), PUB_KEY_SIZE); }

// **The hops a reply came home by** (task p1.34-99), for the job's log to name them: a flooded
// packet arrives with its own path, appended one hop at a time in the order travelled
// (`routeRecvPacket`, src/Mesh.cpp ~L344-356 at the pin), and a direct one has had each hop take
// itself off the front and names none by the time it is here. A path longer than `MeshReply::home`
// carries is left out **whole**: half a path names the wrong hops, and `homeLen` 0 is *no hops
// named* either way.
//
// It is read for the log and for nothing else. The way home a `tellTheWayBack()` tells is still
// task p1.34-98's `homePath_`, which only `onPeerPathRecv` writes.
void AgentMesh::noteReplyHome(const mesh::Packet* pkt) {
  if (pkt == nullptr || !pkt->isRouteFlood()) return;
  const size_t bytes = static_cast<size_t>(pkt->getPathHashCount()) * pkt->getPathHashSize();
  if (bytes == 0 || bytes > sizeof reply_.home) return;
  std::memcpy(reply_.home, pkt->path, bytes);
  reply_.homeLen = static_cast<uint8_t>(pkt->path_len);
}

void AgentMesh::takeText(const uint8_t* data, size_t len, const mesh::Packet* pkt) {
  // A CLI reply carries the repeater's own timestamp and no tag, so every text of CLI data from
  // the peer is handed through while one is awaited - and **which of them is this line's answer
  // is the library's to decide** (task p1.10-49, `JobRunner::awaitCliReply`): the line went out
  // with the two-character prefix `handleCommand` reflects, and a text that does not carry it is
  // a late reply to another line. The rule lives there and not here for the reason task
  // p1.10-47's does: the Walter's `IMesh` filters nothing, and a rule in this file would not
  // hold for it. A text of another type is still dropped here, as it always was.
  if (awaiting_ != Awaiting::Text) return;
  char text[kMaxCliReplyLen + 1];
  uint32_t repeaterClock = 0;
  if (!parseCliReply(data, len, text, sizeof text, &repeaterClock)) {
    LOG_D("mesh: a text of another type arrived from the peer and was dropped");
    return;
  }
  reply_ = MeshReply();
  reply_.kind = MeshReply::Kind::Text;
  reply_.route = routeOf(pkt);
  noteReplyHome(pkt);
  // **A console reply's four bytes are the repeater's own clock** (task p1.36-102), as a login
  // reply's are: `handleCommand`'s answer is a TXT_MSG stamped with `getCurrentTimeUnique()` on
  // the repeater. Nothing matches a text reply on it - it carries no tag of ours - so it is
  // handed through on `tag`, which is the field that holds exactly those four bytes for every
  // other kind of reply, and the library decides what to do with it (`awaitCliReply`).
  reply_.tag = repeaterClock;
  std::memcpy(reply_.text, text, sizeof reply_.text);
}

void AgentMesh::takeResponse(const uint8_t* data, size_t len, const mesh::Packet* pkt) {
  if (len < 4) return;
  if (awaiting_ == Awaiting::Text) {
    // A RESPONSE while a CLI reply is awaited is an old one that took another route home.
    LOG_D("mesh: a response arrived while a text reply was awaited and was dropped");
    return;
  }
  uint32_t tag = 0;
  std::memcpy(&tag, data, 4);
  if (waitingFor_ != 0 && tag != waitingFor_) {
    // Not the reply this job is waiting for - an old one that took another route home. It is
    // dropped rather than read: a tag is how a reply is matched, on both ends. A login waits
    // with `waitingFor_` 0, because its reply carries the repeater's own clock, so this cannot
    // filter one: there the library drops what is not a login reply (task p1.10-47,
    // `JobRunner::awaitLoginReply`).
    LOG_D("mesh: a response with another tag arrived and was dropped");
    return;
  }
  reply_ = MeshReply();
  reply_.kind = MeshReply::Kind::Response;
  reply_.route = routeOf(pkt);
  noteReplyHome(pkt);
  reply_.tag = tag;
  size_t n = len - 4;
  if (n > sizeof reply_.data) n = sizeof reply_.data;
  std::memcpy(reply_.data, data + 4, n);
  reply_.len = static_cast<uint8_t>(n);
}

void AgentMesh::onPeerDataRecv(mesh::Packet* pkt, uint8_t type, int, const uint8_t*, uint8_t* data, size_t len) {
  // A REQ never reaches this: onRecvPacket released it, so nothing here can compose a reply.
  // The packet's own header says how the reply came home (task p1.21-71): a repeater answers
  // direct along a way back it holds and floods when it holds none.
  if (type == PAYLOAD_TYPE_RESPONSE) {
    takeResponse(data, len, pkt);
  } else if (type == PAYLOAD_TYPE_TXT_MSG) {
    takeText(data, len, pkt);
  }
}

bool AgentMesh::onPeerPathRecv(mesh::Packet* pkt, int, const uint8_t*, uint8_t* path, uint8_t path_len,
                               uint8_t extra_type, uint8_t* extra, uint8_t extra_len) {
  // A flooded request is answered with the way back, and the reply rides in `extra`. Take the
  // path - the next transaction of this job goes direct - and the reply with it.
  const uint8_t size = (path_len >> 6) + 1;
  const uint8_t count = path_len & 63;
  if (static_cast<size_t>(size) * count <= MAX_PATH_SIZE) {
    std::memcpy(outPath_, path, static_cast<size_t>(size) * count);
    outPathLen_ = path_len;
    haveOutPath_ = true;
    LOG_D("mesh: the reply came back along a path of %u hop(s); the rest of this job goes direct",
          static_cast<unsigned>(count));
  }
  // **And the packet's own path is the way home** (task p1.34-98). The payload above names the
  // hops the request went **out** by - that is what the repeater copied out of our flood and
  // answered with (`createPathReturn(sender, secret, packet->path, packet->path_len, ...)`,
  // examples/simple_repeater/MyMesh.cpp:732-734 at a2921870) - and `pkt->path` is the hops this
  // reply came **home** by, appended one at a time in the order travelled by every repeater that
  // forwarded it (`routeRecvPacket`, src/Mesh.cpp:344-356). That order is the order a repeater
  // sends along, so it is told as it is and never reversed.
  //
  // It is read **before** `routeRecvPacket` runs, which is where this node's own hash would be
  // appended, so nothing of ours is on it; and only off a **flooded** packet, because a direct
  // one has had each hop take itself off the front and names nothing by the time it arrives.
  // `count` 0 is a reply heard with no hop between, which is a way home and not the absence of
  // one - `homeFrom_` is what tells those two apart.
  if (pkt != nullptr && pkt->isRouteFlood()) {
    const uint8_t homeSize = pkt->getPathHashSize();
    const uint8_t homeHops = pkt->getPathHashCount();
    if (static_cast<size_t>(homeSize) * homeHops <= sizeof homePath_) {
      std::memcpy(homePath_, pkt->path, static_cast<size_t>(homeSize) * homeHops);
      homePathLen_ = pkt->path_len;
      homeFrom_ = WayHome::Flood;
      LOG_D("mesh: the reply itself came home by %u hop(s) of %u byte(s): that is the way home",
            static_cast<unsigned>(homeHops), static_cast<unsigned>(homeSize));
    } else {
      LOG_W("mesh: a flooded reply came home by %u hop(s) of %u byte(s), which is more than this board carries: "
            "the way out reversed stands",
            static_cast<unsigned>(homeHops), static_cast<unsigned>(homeSize));
    }
  }
  if (extra_type == PAYLOAD_TYPE_RESPONSE && extra != nullptr) takeResponse(extra, extra_len, pkt);
  // **false**: nothing is sent from in here. A reciprocal path *is* sent since task p1.21-71 -
  // it is how a reply comes home along the hops the request went out by - but it is sent from
  // `tellTheWayBack()` above, by the job runner, before a login that goes out direct: past the
  // airtime gate and through `dispatch`, so it is inside the login's own slot and its frame is
  // logged like every other. A path return sent from in here would be neither. The rail it does
  // not break is *one send per command*: a way back is not a command, and told twice it is the
  // same way back (docs/library.md section 8).
  return false;
}

void AgentMesh::onTraceRecv(mesh::Packet* pkt, uint32_t tag, uint32_t, uint8_t flags, const uint8_t* path_snrs,
                            const uint8_t* path_hashes, uint8_t path_len) {
  if (awaiting_ != Awaiting::Response) return;
  if (waitingFor_ != 0 && tag != waitingFor_) return;
  const uint8_t hops = static_cast<uint8_t>(path_len >> (flags & 0x03));
  reply_ = MeshReply();
  reply_.kind = MeshReply::Kind::Trace;
  reply_.route = routeOf(pkt);
  noteReplyHome(pkt);
  reply_.tag = tag;
  reply_.traceFlags = flags;
  reply_.traceHashBytes = path_len > MAX_PATH_SIZE ? MAX_PATH_SIZE : path_len;
  std::memcpy(reply_.traceHashes, path_hashes, reply_.traceHashBytes);
  reply_.traceSnrCount = hops > MAX_PATH_SIZE ? MAX_PATH_SIZE : hops;
  std::memcpy(reply_.traceSnrs, path_snrs, reply_.traceSnrCount);
  reply_.traceFinalSnr = pkt->getSNR();
}

// ------------------------------------------------------------------ the neighbours (task p1.8-33)

namespace {
// A direct send on an empty path is a zero-hop send: ROUTE_TYPE_DIRECT and path_len 0, which is
// what Mesh's own zero-hop send sets (Mesh.cpp:717-726 at a2921870) - and it goes through the one
// direct send this file has, so it carries no transport code (test/test_flood_scope holds that).
const uint8_t kNoPath[1] = {0};
}  // namespace

bool AgentMesh::sendDiscovery(uint32_t windowMs) {
  if (peerSet_) return false;
  uint8_t data[observer::kDiscoveryRequestLen];
  uint32_t tag = 0;
  do {
    getRNG()->random(reinterpret_cast<uint8_t*>(&tag), 4);
  } while (tag == 0);  // 0 is "no discovery open"
  observer::discoveryRequest(tag, data);
  mesh::Packet* pkt = createControlData(data, sizeof data);
  if (pkt == nullptr) return false;
  discoverTag_ = tag;
  discoverUntil_ = millis() + windowMs;
  discoveryRequests_++;
  logFrame("tx", pkt, true);
  sendDirect(pkt, kNoPath, 0);
  LOG_I("neighbours: node discovery sent (zero hop, repeaters); taking answers for %lu s", static_cast<unsigned long>(windowMs / 1000));
  return true;
}

uint32_t AgentMesh::queryTimeoutMs() const {
  // neighborDiscoverQueryTimeoutMs (examples/simple_repeater/MyMesh.cpp:1997-2001 at d664d89d):
  // the repeater's SERVER_RESPONSE_DELAY (300 ms, MyMesh.cpp:37 at the pin), its whole CAD
  // deferral window, one retry's overshoot, and the air time of a full packet twice - one of
  // priority 0 ahead of the reply, and the reply itself - at this radio's settings.
  const uint32_t responseAirtime = _radio->getEstAirtimeFor(MAX_PACKET_PAYLOAD + 2);
  return 300u + getCADFailMaxDuration() + 360u + responseAirtime * 2u;
}

observer::QueryStatus AgentMesh::queryRegions(const uint8_t key[observer::kNeighbourKeyLen], char* scopes, size_t cap) {
  if (scopes != nullptr && cap > 0) scopes[0] = '\0';
  if (peerSet_ || key == nullptr) return observer::QueryStatus::SendFailed;
  // The peer, as beginJob sets it: the reply is decrypted only because its source hash is this
  // key's (searchPeersByHash), and endJob below wipes the secret and forgets the peer.
  endJob();
  peer_ = mesh::Identity(key);
  peerSet_ = true;
  haveOutPath_ = false;

  uint8_t plain[observer::kRegionsRequestLen];
  const uint32_t tag = getRTCClock()->getCurrentTimeUnique();
  observer::regionsRequest(tag, plain);
  mesh::Packet* pkt = createAnonDatagram(PAYLOAD_TYPE_ANON_REQ, self_id, peer_, sharedSecret(), plain, sizeof plain);
  if (pkt == nullptr) {
    endJob();
    return observer::QueryStatus::SendFailed;
  }
  regionsQueries_++;
  logFrame("tx", pkt, true);
  sendDirect(pkt, kNoPath, 0);  // direct on an empty path: the repeater answers a regions request only when it was direct

  // The repeater reflects the tag as the reply's first four bytes (handleAnonRegionsReq:
  // "prefix with sender_timestamp, like a tag"), so the reply is matched exactly as a REQ's is.
  const bool got = awaitReply(tag, queryTimeoutMs(), pump_);
  observer::QueryStatus status = observer::QueryStatus::Timeout;
  if (got && reply_.kind == MeshReply::Kind::Response) {
    observer::readRegionsReply(reply_.data, reply_.len, scopes, cap);
    status = observer::QueryStatus::Responded;
  }
  char hex[16];
  mesh::Utils::toHex(hex, key, 4);
  LOG_I("neighbours: regions request to %s: %s%s%s", hex, observer::queryStatusName(status),
        status == observer::QueryStatus::Responded ? ", scopes " : "", status == observer::QueryStatus::Responded ? scopes : "");
  endJob();
  return status;
}

}  // namespace mm
