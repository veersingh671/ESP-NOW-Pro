/*
   CustomBigEspNow - Safe Sender for Large Binary + Text (Fixed Stack Overflow)
   */


#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "CustomBigEspNow.h"

static const uint8_t RECEIVER_MAC[6] = {0x04, 0xb2, 0x47, 0x83, 0x00, 0x90};

static constexpr uint8_t TARGET_CHANNEL = 1;
static constexpr uint8_t MAX_RETRIES = 3;
static constexpr unsigned long ACK_TIMEOUT = 5000;   // 5 seconds for large data

volatile bool ackReceived = false;
volatile uint32_t lastAckMessageId = 0;

// Callback for ACK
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

  if (payload[0] == 0xA1 && payload[1] == 0xC4) {
    uint32_t ackedId;
    memcpy(&ackedId, payload + 4, 4);
    ackReceived = true;
    lastAckMessageId = ackedId;
    Serial.printf("[ACK] Received for MsgID: %lu\n", ackedId);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== CustomBigEspNow Sender - Safe Large Binary Support ===");

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_start();
  esp_wifi_set_channel(TARGET_CHANNEL, WIFI_SECOND_CHAN_NONE);

  esp_wifi_set_promiscuous(true);
  esp_wifi_set_promiscuous_rx_cb(&sender_rx_cb);

  BigEspNow.begin(TARGET_CHANNEL);

  Serial.println("Sender ready - Can send 10KB+ safely\n");
}

// Safe send function with retry + ACK
bool sendLargeData(const uint8_t* data, size_t len, uint8_t msgType) {
  static uint32_t msgCounter = 1;
  uint32_t currentId = msgCounter++;

  Serial.printf("\n[Send] %s | Size: %u bytes | MsgID: %lu\n",
                (msgType == MSG_TYPE_TEXT ? "TEXT" : 
                 msgType == MSG_TYPE_BINARY ? "BINARY" : "JSON"), 
                len, currentId);

  for (uint8_t attempt = 1; attempt <= MAX_RETRIES; attempt++) {
    ackReceived = false;

    Serial.printf("[Attempt %u/%u] Sending...\n", attempt, MAX_RETRIES);

    bool sent = BigEspNow.send(RECEIVER_MAC, data, len, msgType);
    if (!sent) {
      Serial.println("Failed to send");
      delay(600);
      continue;
    }

    unsigned long start = millis();
    while (millis() - start < ACK_TIMEOUT) {
      if (ackReceived && lastAckMessageId == currentId) {
        Serial.println(" MESSAGE DELIVERED SUCCESSFULLY!");
        return true;
      }
      delay(20);
    }

    Serial.println(" Timeout - Retrying...");
    delay(1000);
  }

  Serial.println(" Failed after max retries");
  return false;
}

void loop() {
  static uint32_t counter = 0;

  // === Test 1: Large Text (every 12 seconds) ===
  if (millis() % 12000 < 100) {
    String text = "Large text payload test for CustomBigEspNow library. ";
    text += "This message is designed to be over 10KB when repeated. ";
    text += "Testing reliable transmission with ACK and retransmission. ";

    String largeText = "";
    for (int i = 0; i < 20; i++) largeText += text;   // ~8-10KB

    sendLargeData((const uint8_t*)largeText.c_str(), largeText.length(), MSG_TYPE_TEXT);
  }

  // === Test 2: Binary Data (every 20 seconds) ===
  if (millis() % 20000 < 100) {
    const size_t BINARY_SIZE = 10240;        // 10KB binary
    uint8_t* binaryData = new uint8_t[BINARY_SIZE];   // Allocated on heap (safe!)

    for (size_t i = 0; i < BINARY_SIZE; i++) {
      binaryData[i] = (i + counter) % 256;
    }

    Serial.printf("[Binary Test] Sending %u bytes binary data...\n", BINARY_SIZE);
    sendLargeData(binaryData, BINARY_SIZE, MSG_TYPE_BINARY);

    delete[] binaryData;   // Important: free memory
    counter++;
  }

  delay(50);
}
