/*
 * esp-now-pro - Receiver Example
 *
 * Receives fragmented payloads from multiple peers, verifies CRC-16 per
 * fragment, reassembles full messages safely in update(), and replies with
 * a unicast ACK.
 */

#include <esp-now-pro.h>
#include <cctype>

static constexpr uint8_t TARGET_CHANNEL = 1;

void onDataReceived(const uint8_t* senderMac, uint32_t messageId, uint8_t messageType,
                    const uint8_t* data, size_t len) {
  Serial.println("\n===========================================================================");
  Serial.println("FULL MESSAGE RECEIVED (Multi-Peer + Full Size)");
  Serial.printf("Message ID : %lu | Type: %u | Size: %u bytes (%.1f KB)\n",
                (unsigned long)messageId, (unsigned)messageType,
                (unsigned)len, len / 1024.0f);
  Serial.printf("From MAC   : %02X:%02X:%02X:%02X:%02X:%02X\n",
                senderMac[0], senderMac[1], senderMac[2],
                senderMac[3], senderMac[4], senderMac[5]);

  Serial.println("Content Preview:");
  Serial.println("---");
  for (size_t i = 0; i < len && i < 600; ++i) {
    const unsigned char c = data[i];
    if (std::isprint(c) || c == ' ' || c == '\n') {
      Serial.print(static_cast<char>(c));
    } else {
      Serial.print('.');
    }
  }
  Serial.println("\n---");
  Serial.println("===========================================================================\n");
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== esp-now-pro - Multi-Peer Receiver ===");

  if (!EspNowPro.begin(TARGET_CHANNEL)) {
    Serial.println("Failed to initialize esp-now-pro!");
    return;
  }

  uint8_t ownMac[6] = {0};
  if (EspNowPro.getOwnMac(ownMac)) {
    Serial.printf("Receiver MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  ownMac[0], ownMac[1], ownMac[2], ownMac[3], ownMac[4], ownMac[5]);
  }

  EspNowPro.setAutoAck(true);
  EspNowPro.onReceive(onDataReceived);

  if (!EspNowPro.enableReceive(true)) {
    Serial.println("Failed to enable receive mode!");
    return;
  }

  Serial.println("Receiver ready for multiple peers and 20KB+ transfers.\n");
}

void loop() {
  EspNowPro.update();
  delay(5);
}
