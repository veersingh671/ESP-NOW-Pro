#ifndef CUSTOM_BIG_ESPNOW_H
#define CUSTOM_BIG_ESPNOW_H

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

#define MAX_FRAGMENT_SIZE 1100
#define CUSTOM_MAGIC_BYTES {0xDE, 0xAD, 0xBE, 0xEF}

#define MSG_TYPE_TEXT   0
#define MSG_TYPE_BINARY 1
#define MSG_TYPE_JSON   2
#define MSG_TYPE_ACK    255

struct CustomHeader {
    uint8_t  magic[4];
    uint32_t messageId;
    uint16_t fragIndex;
    uint16_t totalFrags;
    uint16_t dataLen;
    uint16_t crc;
    uint8_t  messageType;
    uint8_t  reserved[3];
};

class CustomBigEspNow {
public:
    CustomBigEspNow();
    bool begin(uint8_t channel = 1);

    // === Multiple Peer Support ===
    bool addPeer(const uint8_t* mac);           // Add a peer
    bool removePeer(const uint8_t* mac);        // Remove a peer
    bool sendToPeer(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type = MSG_TYPE_TEXT);

    // Old functions still work (backward compatible)
    bool send(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type = MSG_TYPE_TEXT);
    bool sendWithId(const uint8_t* peerMac, const uint8_t* data, size_t len, uint32_t msgId, uint8_t type = MSG_TYPE_TEXT);

    uint16_t calcCrc(const uint8_t* buf, size_t len);
    bool sendAck(const uint8_t* peerMac, uint32_t messageId);

private:
    esp_err_t sendFragment(const uint8_t* peerMac, const CustomHeader& hdr, 
                           const uint8_t* payload, size_t payloadLen);
};

extern CustomBigEspNow BigEspNow;

#endif
