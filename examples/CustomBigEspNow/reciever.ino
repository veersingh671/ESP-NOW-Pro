/* =============================================
   Final Receiver - Full Size + Multiple Peers
   ============================================= */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "CustomBigEspNow.h"
#include <map>

struct MessageBuffer {
  uint8_t* data = nullptr;
  uint16_t totalFrags = 0;
  uint16_t receivedFrags = 0;
  uint32_t lastSeen = 0;
  size_t totalLength = 0;
  uint8_t senderMac[6];
};

std::map<uint32_t, MessageBuffer> messageMap;   // Key = messageId

static constexpr uint8_t TARGET_CHANNEL = 1;
static constexpr unsigned long TIMEOUT_MS = 15000;

void promiscuous_rx_cb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_DATA) return;
  if (!buf) return;

  wifi_promiscuous_pkt_t* pkt = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  const uint8_t* frame = pkt->payload;
  if (pkt->rx_ctrl.sig_len < 24 + sizeof(CustomHeader)) return;

  const CustomHeader* hdr = reinterpret_cast<const CustomHeader*>(frame + 24);

  const uint8_t expected[4] = CUSTOM_MAGIC_BYTES;
  if (memcmp(hdr->magic, expected, 4) != 0) return;

  // Ignore ACK packets
  if (hdr->messageType == MSG_TYPE_ACK) return;

  const uint8_t* payload = frame + 24 + sizeof(CustomHeader);

  if (BigEspNow.calcCrc(payload, hdr->dataLen) != hdr->crc) return;

  uint32_t msgId = hdr->messageId;
  auto& msg = messageMap[msgId];

  if (msg.data == nullptr) {   // New message
    msg.totalFrags = hdr->totalFrags;
    msg.totalLength = 0;
    msg.data = new uint8_t[(size_t)hdr->totalFrags * MAX_FRAGMENT_SIZE];
    msg.lastSeen = millis();
    memcpy(msg.senderMac, frame + 10, 6);   // Save sender MAC for ACK
  }

  size_t offset = (size_t)hdr->fragIndex * MAX_FRAGMENT_SIZE;
  memcpy(msg.data + offset, payload, hdr->dataLen);
  msg.totalLength += hdr->dataLen;
  msg.receivedFrags++;
  msg.lastSeen = millis();

  Serial.printf("[RX] MsgID:%lu | Frag %u/%u | %u/%u | From: %02X:%02X:%02X:%02X:%02X:%02X\n",
                msgId, hdr->fragIndex + 1, hdr->totalFrags, msg.receivedFrags, hdr->totalFrags,
                msg.senderMac[0], msg.senderMac[1], msg.senderMac[2],
                msg.senderMac[3], msg.senderMac[4], msg.senderMac[5]);

  // Full message received
  if (msg.receivedFrags == msg.totalFrags) {
    Serial.println("\n" + String(75, '='));
    Serial.println("FULL MESSAGE RECEIVED (Multi-Peer + Full Size)");
    Serial.printf("Message ID : %lu | Size: %u bytes (%.1f KB)\n", msgId, msg.totalLength, msg.totalLength/1024.0);
    Serial.printf("From MAC   : %02X:%02X:%02X:%02X:%02X:%02X\n",
                  msg.senderMac[0], msg.senderMac[1], msg.senderMac[2],
                  msg.senderMac[3], msg.senderMac[4], msg.senderMac[5]);

    Serial.println("Content Preview:");
    Serial.println("---");
    for (size_t i = 0; i < msg.totalLength && i < 600; i++) {
      char c = msg.data[i];
      if (isprint(c) || c == ' ' || c == '\n') Serial.print(c);
      else Serial.print('.');
    }
    Serial.println("\n---");

    // Send ACK to the correct sender
    if (BigEspNow.sendAck(msg.senderMac, msgId)) {
      Serial.println("ACK sent (Unicast)");
    }

    delete[] msg.data;
    messageMap.erase(msgId);
    Serial.println(String(75, '=') + "\n");
  }
}

void cleanupOldMessages() {
  unsigned long now = millis();
  for (auto it = messageMap.begin(); it != messageMap.end(); ) {
    if (now - it->second.lastSeen > TIMEOUT_MS) {
      delete[] it->second.data;
      it = messageMap.erase(it);
    } else {
      ++it;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== Final Receiver - Multi-Peer + Full Size ===");

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_start();
  esp_wifi_set_channel(TARGET_CHANNEL, WIFI_SECOND_CHAN_NONE);

  esp_wifi_set_promiscuous(true);
  esp_wifi_set_promiscuous_rx_cb(&promiscuous_rx_cb);

  Serial.println("Receiver ready for multiple peers and 20KB+ transfers.\n");
}

void loop() {
  cleanupOldMessages();
  delay(30);
}
