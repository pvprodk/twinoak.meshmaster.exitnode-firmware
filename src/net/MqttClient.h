// The board's MQTT client: ESP-IDF's esp-mqtt as the Arduino core at this pin ships it
// (framework-arduinoespressif32 3.20017, ESP-IDF 4.4.7: tools/sdk/esp32s3/include/mqtt/esp-mqtt
// and libmqtt.a, with CONFIG_MQTT_TRANSPORT_WEBSOCKET_SECURE=y in its sdkconfig), behind the
// Client interface the observer's connection state machine drives (src/observer/Connection.h).
// No library is added: the client, its WebSocket transport and esp-tls are the core's own.
//
// What this file decides and the state machine does not:
//
//   verification   every connection verifies the broker's chain. The CA store is the carried
//                  roots (src/agent/TlsRoots.h) or, when the state machine asks for it after a
//                  chain that ended elsewhere, the ESP32 core's own certificate bundle - the
//                  Mozilla roots - through the same attach call WiFiClientSecure uses. A config
//                  with neither is refused here, because esp-tls would then not verify at all,
//                  and the hostname is checked against the certificate as esp-tls does by
//                  default. test/test_tls_policy greps this file like every other.
//   its own task   esp-mqtt runs each connection in a task of its own (kTaskStackBytes of
//                  stack, set here with its arithmetic), so the TLS handshake, the keepalive
//                  and the writes never block the loop task the mesh and the agent run on. A
//                  publish here is an enqueue into esp-mqtt's outbox and returns at once; the
//                  outbox is read back so the state machine can bound it. The lowest the stack
//                  ever got is read on that task at every event and printed by get mqtt.status
//                  (stackLowWater), so the bench can say whether a smaller stack would do - and
//                  since task p1.32-94 the board says so itself, in one warn line, when that
//                  figure falls under mm::platform::kStackLowBytes (src/main.cpp watches it).
//   its handshake  and what that handshake costs the internal heap is measured here (task
//                  p1.32-94, HandshakeCost): the free heap at open(), the least mbedtls's own
//                  allocator saw from there to the event that ended the handshake
//                  (src/platform/TlsHeap.h's slot channel), and when. The gate reads it
//                  (src/observer/Connection.h) and `get mqtt.status` prints it, because the
//                  moment a slot opens in is the expensive moment and nothing measured it.
//   its turn       a handshake is also where this client **takes the board's turn** on a board
//                  without PSRAM (src/platform/Handshakes.h): taken in open(), released on this
//                  client's own task at the event that ends the handshake, because the loop task
//                  would only hear about that a pass later. While it is held, **every** call of
//                  the uplink waits for it - fifteen seconds at most, and then it goes anyway
//                  (task p1.31-95; until that task only a call that had to open a connection
//                  waited, and one over the kept connection could land inside this handshake).
//   events         esp-mqtt reports on its own task; they are kept in a small ring under a
//                  spinlock and handed to the state machine one per loop() pass, as a kind and
//                  one short reason - a CONNACK code's meaning, an esp-tls error's name - and
//                  never a byte of what was sent or received.
//   closing        close() destroys the client, which stops its task (esp-mqtt joins it) and
//                  frees the TLS context and the buffers: what a connection holds (about 63 KB
//                  of internal heap on a Heltec V3, measured - src/observer/Board.h) goes back
//                  to the heap, which is the point when the uplink is short of it. The join can
//                  take as long as the client's current network operation, ten seconds at most.
//
// Board-only. Sizes (task p1.8-31, the arithmetic in the .cpp): the receive buffer is small
// (this client subscribes to nothing; a CONNACK and a PUBACK are a few bytes), the send buffer
// holds the largest thing ever sent whole - the CONNECT with its token and its will, which is
// larger than a packet message - and the task's stack is esp-mqtt's default, set explicitly.

#pragma once

#include <cstddef>
#include <cstdint>

#include <freertos/FreeRTOS.h>

#include "observer/Connection.h"

// esp-mqtt's handle, as mqtt_client.h declares it; the header itself is included by the .cpp only.
typedef struct esp_mqtt_client* esp_mqtt_client_handle_t;

namespace mm {

class MqttClient : public observer::Client {
 public:
  MqttClient();

  bool open(const observer::ClientConfig& cfg, char* reason, size_t cap) override;
  void close() override;
  bool publish(const char* topic, const char* payload, size_t len, uint8_t qos, bool retain) override;
  observer::ClientEvent takeEvent(observer::ErrorKind& kind, char* reason, size_t cap) override;
  size_t outboxBytes() override;
  bool lastHandshake(observer::HandshakeCost& out) override;

  bool isOpen() const { return client_ != nullptr; }

  // Which slot this client is and whose turn it takes (task p1.32-94). A client given no turn
  // takes none and nothing ever waits for it, which is every board with PSRAM.
  void takeTurnsWith(platform::HandshakeTurn* turn, int slot) {
    turn_ = turn;
    slot_ = slot;
  }

  // The task's stack (bytes), and the least of it that was ever free since the client was
  // opened - read on esp-mqtt's own task at every event; 0 until the first event. The bench's
  // figure for whether the stack could be smaller.
  static constexpr uint32_t kTaskStackBytes = 6144;
  uint32_t stackLowWater() const { return stackLowWater_; }

  // esp-mqtt's callback lands here, on esp-mqtt's task: `event` is an esp_mqtt_event_handle_t.
  void onEvent(void* event);

 private:
  struct Pending {
    observer::ClientEvent event = observer::ClientEvent::None;
    observer::ErrorKind kind = observer::ErrorKind::Other;
    char reason[observer::kReasonCap] = {0};
  };
  static constexpr int kPendingCap = 4;

  void push(const Pending& p);
  // The handshake that open() began has ended: stop the watch, let the turn go, and keep the
  // figures when `keep` (an event that ended it) rather than discard them (an open() that never
  // got as far as a handshake, or a close() over one nobody ever saw end). Called on esp-mqtt's
  // task and on the loop task both, and does nothing when no handshake is in flight.
  void endHandshake(bool keep);

  esp_mqtt_client_handle_t client_ = nullptr;
  bool connected_ = false;
  volatile uint32_t stackLowWater_ = 0;
  platform::HandshakeTurn* turn_ = nullptr;
  int slot_ = 0;
  // What the last handshake cost (observer::HandshakeCost). Written on esp-mqtt's own task at
  // the event that ends a handshake and read on the loop task, so `volatile` with plain
  // assignment - stackLowWater_ above and src/platform/TlsHeap.cpp's watch strike the same
  // bargain - and `handshakeAny_` is set **last**, so a reader never assembles half a record.
  volatile bool handshaking_ = false;
  volatile bool handshakeAny_ = false;
  volatile uint32_t handshakeBefore_ = 0;
  volatile uint32_t handshakeLowest_ = 0;
  volatile uint32_t handshakeAtMillis_ = 0;
  portMUX_TYPE mux_;
  Pending pending_[kPendingCap];
  int pendingHead_ = 0;
  int pendingCount_ = 0;
};

}  // namespace mm
