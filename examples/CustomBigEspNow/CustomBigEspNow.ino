/* 
   CustomBigEspNow - Sender for 20KB+ Mixed Binary + Text
    */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "CustomBigEspNow.h"

static const uint8_t RECEIVER_MAC[6] = {0x04, 0xb2, 0x47, 0x83, 0x00, 0x90};
static constexpr uint8_t TARGET_CHANNEL = 1;
static constexpr uint8_t MAX_RETRIES = 3;
static constexpr unsigned long ACK_TIMEOUT = 6000;   // 6 seconds

volatile bool ackReceived = false;
volatile uint32_t lastAckMessageId = 0;

// Callback to catch ACK
void sender_rx_cb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_DATA) return;
  if (!buf) return;

  wifi_promiscuous_pkt_t* pkt = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  const uint8_t* frame = pkt->payload;
  if (pkt->rx_ctrl.sig_len < 24 + sizeof(CustomHeader)) return;

  const CustomHeader* hdr = reinterpret_cast<const CustomHeader*>(frame + 24);
  const uint8_t expected[4] = CUSTOM_MAGIC_BYTES;
  if (memcmp(hdr->magic, expected, 4) != 0) return;

  const uint8_t* payload = frame + 24 + sizeof(CustomHeader);

  if (hdr->messageType == MSG_TYPE_ACK && payload[0] == 0xA1 && payload[1] == 0xC4) {
    uint32_t ackId;
    memcpy(&ackId, payload + 4, 4);
    ackReceived = true;
    lastAckMessageId = ackId;
    Serial.printf("[ACK] Received for MsgID %lu\n", ackId);
  }
}

bool sendLargeData(const uint8_t* data, size_t len) {
  static uint32_t msgIdCounter = 1000;
  uint32_t msgId = msgIdCounter++;

  Serial.printf("\n[SENDING] %u bytes (%.1f KB) | MsgID:%lu\n", len, len/1024.0, msgId);

  unsigned long startTime = millis();
  bool success = false;

  for (uint8_t attempt = 1; attempt <= MAX_RETRIES; attempt++) {
    ackReceived = false;

    Serial.printf("[Attempt %d/%d] Sending %.1f KB...\n", attempt, MAX_RETRIES, len/1024.0);

    if (BigEspNow.sendWithId(RECEIVER_MAC, data, len, msgId, MSG_TYPE_BINARY)) {
      Serial.println("   Waiting for ACK...");

      unsigned long waitStart = millis();
      while (millis() - waitStart < ACK_TIMEOUT) {
        if (ackReceived && lastAckMessageId == msgId) {
          unsigned long totalTime = millis() - startTime;
          float speed = (len / 1024.0f) / (totalTime / 1000.0f);
          Serial.println("20KB+ TRANSFER SUCCESS!");
          Serial.printf("   Time: %lu ms | Speed: %.2f KB/s\n", totalTime, speed);
          success = true;
          break;
        }
        delay(20);
      }
    }

    if (success) break;

    Serial.println("   No ACK - Retrying...");
    delay(900 * attempt);
  }

  if (!success) Serial.println(" Failed after max retries");
  return success;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== 20KB+ Mixed Binary + Text Sender ===");

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_start();
  esp_wifi_set_channel(TARGET_CHANNEL, WIFI_SECOND_CHAN_NONE);

  esp_wifi_set_promiscuous(true);
  esp_wifi_set_promiscuous_rx_cb(&sender_rx_cb);

  BigEspNow.begin(TARGET_CHANNEL);

  Serial.println("Sender ready for 20KB+ transfers...\n");
}

void loop() {
  // Create ~22KB mixed data (text + binary)
  const size_t DATA_SIZE = 22528;   // 22 KB
  uint8_t* bigData = new uint8_t[DATA_SIZE];

  String text = "CustomBigEspNow 20KB+ Test - Mixed Binary + Text | Uttar Pradesh | March 2026 ";
  size_t textLen = text.length();

  for (size_t i = 0; i < DATA_SIZE; i++) {
    if (i < textLen * 10) {
      bigData[i] = text[i % textLen];           // Text part
    } else {
      bigData[i] = (uint8_t)(i % 251);          // Binary part
    }
  }

  sendLargeData(bigData, DATA_SIZE);

  delete[] bigData;

  Serial.println("\-----\n");
  delay(12000);   // 12 seconds between transfers
}
