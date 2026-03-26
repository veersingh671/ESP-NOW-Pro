/* =============================================
   CustomBigEspNow - Sender with Reliable ACK + Retransmission
   ============================================= */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "CustomBigEspNow.h"

// Receiver MAC
static const uint8_t RECEIVER_MAC[6] = {0x04, 0xb2, 0x47, 0x83, 0x00, 0x90};

static constexpr uint8_t TARGET_CHANNEL = 1;
static constexpr uint8_t MAX_RETRIES = 3;
static constexpr unsigned long ACK_TIMEOUT = 3000;   // 3 seconds

// Global variables for ACK synchronization
volatile bool ackReceived = false;
volatile uint32_t lastAckMessageId = 0;

// Promiscuous callback for ACKs
void sender_rx_cb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_DATA) return;
  if (!buf) return;

  wifi_promiscuous_pkt_t* pkt = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  const uint8_t* frame = pkt->payload;
  int frame_len = pkt->rx_ctrl.sig_len;

  if (frame_len < 24 + sizeof(CustomHeader)) return;

  const CustomHeader* hdr = reinterpret_cast<const CustomHeader*>(frame + 24);

  const uint8_t expected[4] = CUSTOM_MAGIC_BYTES;
  if (memcmp(hdr->magic, expected, 4) != 0) return;

  const uint8_t* payload = frame + 24 + sizeof(CustomHeader);

  // Check for ACK packet
  if (payload[0] == 0xA1 && payload[1] == 0xC4) {
    uint32_t ackedId;
    memcpy(&ackedId, payload + 4, 4);

    ackReceived = true;
    lastAckMessageId = ackedId;
    Serial.printf("[ACK] Received confirmation for MsgID: %lu\n", ackedId);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== CustomBigEspNow Sender - Fixed ACK + Retransmission ===");

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_start();
  esp_wifi_set_channel(TARGET_CHANNEL, WIFI_SECOND_CHAN_NONE);

  esp_wifi_set_promiscuous(true);
  esp_wifi_set_promiscuous_rx_cb(&sender_rx_cb);

  BigEspNow.begin(TARGET_CHANNEL);

  Serial.print("Receiver MAC: ");
  for (int i = 0; i < 6; i++) Serial.printf("%02X%s", RECEIVER_MAC[i], i<5 ? ":" : "\n");
  Serial.println("Sender ready with improved ACK logic\n");
}

bool sendWithAck(const uint8_t* data, size_t len) {
  static uint32_t messageIdCounter = 1;
  uint32_t currentMsgId = messageIdCounter++;

  Serial.printf("\n[Send] Starting transmission of %u bytes (MsgID: %lu)\n", len, currentMsgId);

  for (uint8_t attempt = 1; attempt <= MAX_RETRIES; attempt++) {
    ackReceived = false;                    // Reset flag
    lastAckMessageId = 0;

    Serial.printf("[Attempt %u/%u] Sending message...\n", attempt, MAX_RETRIES);

    bool sent = BigEspNow.send(RECEIVER_MAC, data, len);
    if (!sent) {
      Serial.println("Failed to queue fragments");
      delay(400);
      continue;
    }

    // Wait for ACK with timeout
    unsigned long startTime = millis();
    bool gotAck = false;

    while (millis() - startTime < ACK_TIMEOUT) {
      if (ackReceived && lastAckMessageId == currentMsgId) {
        gotAck = true;
        break;
      }
      delay(10);
    }

    if (gotAck) {
      Serial.println(" MESSAGE DELIVERED SUCCESSFULLY! (ACK received)");
      return true;
    } 
    Serial.printf("  No ACK received within timeout. Retrying...\n");
    delay(500);  
  }

  Serial.println(" FAILED: Message not delivered after maximum retries");
  return false;
}

void loop() {
  String base = "This is a reliable unicast test with ACK and retransmission support. Working on CustomBigEspNow library. ";
  String payload = "";
  for (int i = 0; i < 13; i++) payload += base;

  size_t len = payload.length();

  sendWithAck((const uint8_t*)payload.c_str(), len);

  Serial.println("-----------------------");
  delay(6000);   
}
