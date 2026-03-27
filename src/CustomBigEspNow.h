#ifndef CUSTOM_BIG_ESPNOW_H
#define CUSTOM_BIG_ESPNOW_H

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

// Safe size (important for stability)
#define MAX_FRAGMENT_SIZE 1100

//  Magic identifier
#define CUSTOM_MAGIC_BYTES {0xDE, 0xAD, 0xBE, 0xEF}

//  Message Types
#define MSG_TYPE_TEXT   0
#define MSG_TYPE_BINARY 1
#define MSG_TYPE_JSON   2
#define MSG_TYPE_ACK    255

// ================= HEADER =================
struct CustomHeader {
    uint8_t  magic[4];
    uint32_t messageId;
    uint16_t fragIndex;
    uint16_t totalFrags;
    uint16_t dataLen;
    uint16_t crc;
    uint8_t  messageType;   // IMPORTANT
    uint8_t  reserved[3];   // alignment safety
};

// ================= CLASS =================
class CustomBigEspNow {
public:
    CustomBigEspNow();

    // Init
    bool begin(uint8_t channel = 1);

    //  Basic send (auto ID)
    bool send(const uint8_t* peerMac,
              const uint8_t* data,
              size_t len,
              uint8_t type = MSG_TYPE_TEXT);

    // Controlled send (FIXED ACK ISSUE)
    bool sendWithId(const uint8_t* peerMac,
                    const uint8_t* data,
                    size_t len,
                    uint32_t msgId,
                    uint8_t type = MSG_TYPE_TEXT);

    //  CRC
    uint16_t calcCrc(const uint8_t* buf, size_t len);

    // ACK sender
    bool sendAck(const uint8_t* peerMac, uint32_t messageId);

private:
    esp_err_t sendFragment(const uint8_t* peerMac,
                           const CustomHeader& hdr,
                           const uint8_t* payload,
                           size_t payloadLen);
};

// Global instance
extern CustomBigEspNow BigEspNow;

#endif
