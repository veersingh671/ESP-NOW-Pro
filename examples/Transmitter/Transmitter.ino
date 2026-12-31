/*
 * esp-now-pro - Transmitter Example
 *
 * Sends a 22 KB mixed text + binary payload fragmented over raw 802.11 frames
 * and waits for a unicast ACK from the receiver.
 */

#include <esp-now-pro.h>
#include <cstring>
#include <vector>

// Replace with your receiver ESP32's STA MAC address
static const uint8_t RECEIVER_MAC[6] = {0x04, 0xB2, 0x47, 0x83, 0x00, 0x90};
static constexpr uint8_t TARGET_CHANNEL = 1;
static constexpr uint8_t MAX_RETRIES = 3;
static constexpr uint32_t ACK_TIMEOUT_MS = 6000;

static bool ackReceived = false;
static uint32_t lastAckMessageId = 0;

void onAckReceived(const uint8_t* senderMac, uint32_t messageId) {
  if (std::memcmp(senderMac, RECEIVER_MAC, 6) != 0) {
    return;
  }
  ackReceived = true;
  lastAckMessageId = messageId;
  Serial.printf("[ACK] Received from %02X:%02X:%02X:%02X:%02X:%02X for MsgID %lu\n",
                senderMac[0], senderMac[1], senderMac[2],
                senderMac[3], senderMac[4], senderMac[5],
                (unsigned long)messageId);
}

bool sendLargeData(const uint8_t* data, size_t len) {
  Serial.printf("\n[SENDING] %u bytes (%.1f KB)\n", (unsigned)len, len / 1024.0f);

  const uint32_t transferStart = millis();

  for (uint8_t attempt = 1; attempt <= MAX_RETRIES; ++attempt) {
    ackReceived = false;
    Serial.printf("[Attempt %u/%u] Sending %.1f KB...\n",
                  (unsigned)attempt, (unsigned)MAX_RETRIES, len / 1024.0f);

    if (EspNowPro.sendToPeer(RECEIVER_MAC, data, len, ESP_NOW_PRO_MSG_BINARY)) {
      const uint32_t msgId = EspNowPro.getLastMessageId();
      Serial.printf("   Waiting for ACK (MsgID %lu)...\n", (unsigned long)msgId);

      const uint32_t waitStart = millis();
      while ((millis() - waitStart) < ACK_TIMEOUT_MS) {
        EspNowPro.update();
        if (ackReceived && lastAckMessageId == msgId) {
          const uint32_t totalTime = millis() - transferStart;
          const float seconds = (totalTime > 0) ? (totalTime / 1000.0f) : 0.001f;
          const float speed = (len / 1024.0f) / seconds;
          Serial.println("20KB+ TRANSFER SUCCESS!");
          Serial.printf("   Time: %lu ms | Speed: %.2f KB/s\n",
                        (unsigned long)totalTime, speed);
          return true;
        }
        delay(10);
      }
    } else {
      Serial.println("   Fragment transmission failed.");
    }

    Serial.println("   No ACK - Retrying...");
    delay(900UL * attempt);
  }

  Serial.println("Failed after max retries");
  return false;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("esp-now-pro - 20KB+ Mixed Binary + Text Transmitter");

  if (!EspNowPro.begin(TARGET_CHANNEL)) {
    Serial.println("Failed to initialize esp-now-pro!");
    return;
  }

  uint8_t ownMac[6] = {0};
  if (EspNowPro.getOwnMac(ownMac)) {
    Serial.printf("Transmitter MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  ownMac[0], ownMac[1], ownMac[2], ownMac[3], ownMac[4], ownMac[5]);
  }

  if (!EspNowPro.addPeer(RECEIVER_MAC)) {
    Serial.println("Failed to add receiver peer!");
    return;
  }

  EspNowPro.onAck(onAckReceived);
  if (!EspNowPro.enableReceive(true)) {
    Serial.println("Failed to enable ACK reception!");
    return;
  }

  Serial.println("Sender ready for 20KB+ transfers...\n");
}

void loop() {
  constexpr size_t DATA_SIZE = 22528;
  std::vector<uint8_t> bigData(DATA_SIZE);

  const char* text = "esp-now-pro 20KB+ Test - Binary + Text ";
  const size_t textLen = std::strlen(text);

  for (size_t i = 0; i < DATA_SIZE; ++i) {
    if (i < textLen * 12) {
      bigData[i] = static_cast<uint8_t>(text[i % textLen]);
    } else {
      bigData[i] = static_cast<uint8_t>(i % 251);
    }
  }

  sendLargeData(bigData.data(), bigData.size());

  Serial.println("\n----------------------------------------\n");
  delay(12000);
}
