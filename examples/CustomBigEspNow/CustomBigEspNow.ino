/* =============================================
   Final Sender Sketch for CustomBigEspNow Library
   ============================================= */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "CustomBigEspNow.h"   // Your library header

// Target channel – MUST match the receiver!
static constexpr uint8_t TARGET_CHANNEL = 1;

// Use broadcast MAC for easy testing (both devices receive)
static const uint8_t BROADCAST_MAC[6] = {0xb0, 0xcb, 0xd8, 0xc6, 0x02, 0x88};

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== Custom Big ESP-NOW Sender (Final Version) ===");
  Serial.printf("Target channel: %d\n", TARGET_CHANNEL);

  // ───────────────────────────────────────────────
  // Full WiFi low-level initialization (fixes invalid interface error)
  // ───────────────────────────────────────────────
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  delay(100);

  Serial.print("Initializing WiFi... ");
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_err_t err = esp_wifi_init(&cfg);
  if (err != ESP_OK) {
    Serial.printf("FAILED: esp_wifi_init → %d (0x%X)\n", err, err);
    while (true) delay(2000);
  }

  err = esp_wifi_start();
  if (err != ESP_OK) {
    Serial.printf("FAILED: esp_wifi_start → %d (0x%X)\n", err, err);
    while (true) delay(2000);
  }
  Serial.println("OK");

  // Set fixed channel
  Serial.print("Setting channel... ");
  err = esp_wifi_set_channel(TARGET_CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (err != ESP_OK) {
    Serial.printf("FAILED: esp_wifi_set_channel → %d (0x%X)\n", err, err);
    while (true) delay(2000);
  }
  Serial.println("OK");

  // Optional: print our own MAC for reference (useful if you switch to unicast later)
  uint8_t ownMac[6];
  esp_wifi_get_mac(WIFI_IF_STA, ownMac);
  Serial.print("Our MAC address: ");
  for (int i = 0; i < 6; i++) {
    Serial.printf("%02X%s", ownMac[i], (i < 5) ? ":" : "\n");
  }

  // Initialize your custom library
  Serial.print("Initializing BigEspNow... ");
  if (!BigEspNow.begin(TARGET_CHANNEL)) {
    Serial.println("FAILED");
    while (true) delay(2000);
  }
  Serial.println("OK");

  Serial.println("\nSender ready. Starting transmissions in 3 seconds...\n");
  delay(3000);
}

void loop() {
  // Example payload – change size/frequency/content as needed
  const char* message = 
    "This is a test message from CustomBigEspNow sender. "
    "We are sending more than 250 bytes to test fragmentation. "
    "Fragmentation allows large data transfer over raw WiFi frames. "
    "Current time: February 2026. Testing reliability... 1234567890 "
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz "
    "The quick brown fox jumps over the lazy dog. "
    "End of message.";

  size_t payloadLen = strlen(message);

  Serial.printf("Sending %u bytes (expecting %u fragments)...\n",
                payloadLen,
                (payloadLen + MAX_FRAGMENT_SIZE - 1) / MAX_FRAGMENT_SIZE);

  bool success = BigEspNow.send(BROADCAST_MAC, (const uint8_t*)message, payloadLen);

  if (success) {
    Serial.println("All fragments queued successfully ✓");
  } else {
    Serial.println("Send failed ✗ (check receiver or distance)");
  }

  Serial.println("----------------------------------------");
  delay(6000);  // Send every 6 seconds – adjust as needed
}