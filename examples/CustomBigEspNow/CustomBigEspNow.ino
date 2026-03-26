/*
   CustomBigEspNow - Sender (Unicast Version)
  */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "CustomBigEspNow.h"

// Receiver MAC Address 
static const uint8_t RECEIVER_MAC[6] = {0x04, 0xb2, 0x47, 0x83, 0x00, 0x90};

static constexpr uint8_t TARGET_CHANNEL = 1;

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== CustomBigEspNow Sender - Unicast Mode ===");

  // Full WiFi initialization
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_start();
  esp_wifi_set_channel(TARGET_CHANNEL, WIFI_SECOND_CHAN_NONE);

  BigEspNow.begin(TARGET_CHANNEL);

  Serial.print("Receiver MAC: ");
  for (int i = 0; i < 6; i++) {
    Serial.printf("%02X%s", RECEIVER_MAC[i], i < 5 ? ":" : "\n");
  }
  Serial.println("Sender ready - Using Unicast\n");
}

void loop() {
  // Create a long readable test message
  String longMessage = "Hello from Sender! This is a test of Unicast mode with CustomBigEspNow. ";
  longMessage += "Fragmentation + Reassembly is working. Hello from Uttar Pradesh. ";
  longMessage += "Current test: March 2026. Sending large payload using unicast. ";

  // Make it bigger (~2800 bytes)
  String bigPayload = "";
  for (int i = 0; i < 8; i++) {
    bigPayload += longMessage;
  }

  size_t len = bigPayload.length();

  Serial.printf("Sending %u bytes to receiver (%u fragments)...\n", 
                len, (len + MAX_FRAGMENT_SIZE - 1) / MAX_FRAGMENT_SIZE);

  bool success = BigEspNow.send(RECEIVER_MAC, (const uint8_t*)bigPayload.c_str(), len);

  if (success) {
    Serial.println("All fragments sent successfully (Unicast)");
  } else {
    Serial.println("Send failed");
  }

  Serial.println("----------------------------------------");
  delay(7000);   // Send every 7 seconds
}
