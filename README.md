# esp-now-pro

An ESP32 Arduino library for sending **large payloads beyond standard ESP-NOW's 250-byte limit** over connectionless Wi-Fi, with automatic fragmentation, per-fragment CRC-16 checks, duplicate filtering, multi-peer reassembly, and optional end-to-end acknowledgments (ACKs).

---

## Why `esp-now-pro`? How Is It Different from Ordinary ESP-NOW?

Ordinary **ESP-NOW** (`<esp_now.h>`) is designed for tiny control packets (up to **250 bytes** per message in ESP-NOW v1.0). Sending JSON payloads, images, sensor batches, audio chunks, or configuration blobs with ordinary ESP-NOW requires writing your own chunking protocol, sequence tracking, out-of-order reassembly, duplicate filtering, and end-to-end ACKs.

`esp-now-pro` replaces that boilerplate with a single library designed specifically for larger connectionless transfers on ESP32.

### Side-by-Side Comparison

| Feature | Ordinary ESP-NOW (`esp_now.h`) | `esp-now-pro` (`esp-now-pro.h`) |
| --- | --- | --- |
| **Max Payload Size** | **250 bytes** per packet (v1.0) | **Multi-kilobyte payloads** (default limit **128 KB** via `setMaxMessageSize()`, up to `65,535 × 1,100` bytes theoretically, bounded by RAM) |
| **Underlying Transport** | Espressif Vendor-Specific 802.11 Action frames | Raw IEEE 802.11 non-QoS Data frames (`esp_wifi_80211_tx`) + Wi-Fi promiscuous RX (`WIFI_PROMIS_FILTER_MASK_DATA`) |
| **Fragmentation & Reassembly** | Manual (must be written by the user) | **Built-in:** splits into **1,100-byte** fragments (`ESP_NOW_PRO_MAX_FRAGMENT_SIZE`) and reassembles out-of-order chunks automatically |
| **Duplicate & Collision Handling** | None at application message level | Tracks `(senderMac, messageId)` pairs + per-fragment bitmap so multi-peer traffic and retries never collide or double-count |
| **Integrity Checking** | Hardware 802.11 MAC FCS only | Hardware PHY/FCS filtering (`rx_state == 0`), magic-byte + length bounds validation, **and** per-fragment **CRC-16** (`0xFFFF` / `0xA001`) |
| **Delivery Confirmation (ACK)** | MAC-layer TX status callback per 250B frame only | Optional **end-to-end unicast ACK** (`setAutoAck(true)` / `sendAck()`) sent only after the entire reassembled message passes verification |
| **Peer Registration** | Mandatory `esp_now_add_peer()` before every unicast send | Supports **both** registered peers (`addPeer()`, `sendToPeer()`, or `nullptr` to send to all registered peers) **and** ad-hoc direct MAC sends (`send()`, `sendWithId()`) |
| **Thread / Callback Safety** | User callback runs in Wi-Fi task context | Promiscuous RX validates & pushes into a FreeRTOS queue; `EspNowPro.update()` reassembles and fires user callbacks safely in `loop()` |
| **Encryption** | Built-in CCMP (PMK / LMK) for paired peers | **Unencrypted** raw 802.11 frames (encrypt payload at the application layer if confidentiality is required) |
| **Wire Compatibility** | Standard ESP-NOW protocol | Custom `EspNowProHeader` (20-byte) protocol — **both** sender and receiver must use `esp-now-pro` |

---

## Trade-offs & When to Use Which

### Choose `esp-now-pro` when:
- You need to transfer **> 250 bytes** (e.g., 1 KB – 100+ KB JSON, telemetry logs, buffers, binary blobs) without setting up a TCP/HTTP server or Wi-Fi AP connection.
- Multiple transmitters send large messages to one or more receivers on the same channel.
- You want built-in per-fragment CRC-16, duplicate filtering, stale-buffer expiration, and full-message ACK callbacks.

### Choose Ordinary ESP-NOW (`esp_now.h`) when:
- Your messages are **≤ 250 bytes** and latency/power consumption is critical.
- You need **hardware CCMP encryption** (PMK/LMK) built into the link layer.
- You cannot enable Wi-Fi promiscuous mode on the receiver.

### Important Limitations to Know
1. **Same Channel Required:** Transmitter and receiver must be initialized on the same Wi-Fi channel (`EspNowPro.begin(channel)`, `1–14`).
2. **No Link-Layer Encryption:** Raw 802.11 frames injected with `esp_wifi_80211_tx()` are unencrypted. Do not transmit plaintext secrets without application-layer encryption.
3. **Full-Message Retry:** ACKs confirm completion of the full message (`messageId`). If a fragment is lost, the sender retries the message (duplicate fragments already received are safely ignored if the message hasn't timed out, or the sender can resend).
4. **Call `EspNowPro.update()` Regularly:** When receiving data or ACKs (`enableReceive()`), call `EspNowPro.update()` in `loop()` so queued frames are drained and expired partial buffers are freed.

---

## Installation

### Arduino IDE / Library Manager
1. Open **Sketch → Include Library → Manage Libraries...** and search for `esp-now-pro` (once indexed), **or** download this repository as a ZIP and install via **Sketch → Include Library → Add .ZIP Library...**.
2. Include the library in your sketch:
   ```cpp
   #include <esp-now-pro.h>
   ```

### Supported Hardware
- **ESP32** (`architectures=esp32`, Arduino-ESP32 core)

---

## Quick Start

### Transmitter

```cpp
#include <esp-now-pro.h>
#include <cstring>

static const uint8_t RECEIVER_MAC[6] = {0x04, 0xB2, 0x47, 0x83, 0x00, 0x90};

void setup() {
  Serial.begin(115200);
  EspNowPro.begin(1);                // Channel 1
  EspNowPro.addPeer(RECEIVER_MAC);   // Register receiver peer
}

void loop() {
  const char* msg = "Hello from esp-now-pro!";
  EspNowPro.sendToPeer(
      RECEIVER_MAC,
      reinterpret_cast<const uint8_t*>(msg),
      std::strlen(msg),
      ESP_NOW_PRO_MSG_TEXT);
  delay(5000);
}
```

### Receiver

```cpp
#include <esp-now-pro.h>

void onDataReceived(const uint8_t* senderMac, uint32_t messageId, uint8_t messageType,
                    const uint8_t* data, size_t len) {
  Serial.printf("Received %u bytes (MsgID: %lu, Type: %u)\n",
                (unsigned)len, (unsigned long)messageId, (unsigned)messageType);
}

void setup() {
  Serial.begin(115200);
  EspNowPro.begin(1);                // Must match transmitter channel
  EspNowPro.setAutoAck(true);        // Send unicast ACK on complete message
  EspNowPro.onReceive(onDataReceived);
  EspNowPro.enableReceive();
}

void loop() {
  EspNowPro.update();
  delay(5);
}
```

---

## API Reference

### Initialization & Lifecycle
- `bool begin(uint8_t channel = 1)` — Initializes `WIFI_STA`, disables Wi-Fi power save, sets channel (`1–14`), and reads STA MAC.
- `void end()` — Disables promiscuous RX, frees pending reassembly buffers, and clears peers.

### Peer Management & Sending
- `bool addPeer(const uint8_t* mac)` — Registers up to `ESP_NOW_PRO_MAX_PEERS` (20) peers.
- `bool removePeer(const uint8_t* mac)` — Removes a registered peer.
- `bool hasPeer(const uint8_t* mac) const` — Checks whether a peer is registered.
- `size_t peerCount() const` / `void clearPeers()` — Queries or clears registered peers.
- `bool sendToPeer(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type = ESP_NOW_PRO_MSG_TEXT)` — Sends to a registered peer, or to **all** registered peers if `peerMac == nullptr`.
- `bool send(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type = ESP_NOW_PRO_MSG_TEXT)` — Sends directly to any MAC without requiring `addPeer()`.
- `bool sendWithId(const uint8_t* peerMac, const uint8_t* data, size_t len, uint32_t msgId, uint8_t type = ESP_NOW_PRO_MSG_TEXT)` — Sends directly using an explicit `messageId`.
- `uint32_t getLastMessageId() const` — Returns the `messageId` used by the last send call.

### Receiving, ACKs & Tuning
- `bool enableReceive(bool filterByDestinationMac = true)` — Starts promiscuous RX queueing; when `true`, accepts only frames addressed to this ESP32's MAC or broadcast (`FF:FF:FF:FF:FF:FF`).
- `void disableReceive()` — Stops promiscuous RX and releases RX queue resources.
- `void update()` — Processes queued fragments, triggers `onReceive` / `onAck`, and expires timed-out incomplete messages.
- `void onReceive(EspNowProReceiveCallback cb)` — Registers callback for completed messages.
- `void onAck(EspNowProAckCallback cb)` — Registers callback for received ACKs.
- `void setAutoAck(bool enabled)` — Automatically sends a unicast ACK when a message finishes reassembly.
- `bool sendAck(const uint8_t* peerMac, uint32_t messageId)` — Manually sends an ACK for a `messageId`.
- `void setFragmentDelay(uint16_t delayMs)` — Inter-fragment delay in ms (default `6`).
- `void setReassemblyTimeout(uint32_t timeoutMs)` — Incomplete message expiration in ms (default `15000`).
- `void setMaxMessageSize(size_t maxBytes)` — Maximum allowed reassembled payload size (default `131072` bytes).
- `bool getOwnMac(uint8_t* outMac) const` — Copies this device's 6-byte STA MAC address.
- `uint16_t calcCrc(const uint8_t* buf, size_t len) const` — Computes Modbus CRC-16 (`0xFFFF` / `0xA001`).

---

## Examples

- [`examples/Transmitter/Transmitter.ino`](examples/Transmitter/Transmitter.ino) — Sends a 22 KB mixed text + binary payload with retry logic and ACK timing.
- [`examples/Receiver/Receiver.ino`](examples/Receiver/Receiver.ino) — Multi-peer receiver that prints payload previews and replies with unicast ACKs.

---

## License

MIT License — see [`LICENSE`](LICENSE).
