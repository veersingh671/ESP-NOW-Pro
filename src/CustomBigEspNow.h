#ifndef CUSTOM_BIG_ESPNOW_H
#define CUSTOM_BIG_ESPNOW_H

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

#define MAX_FRAGMENT_SIZE 1250
#define CUSTOM_MAGIC_BYTES {0xDE, 0xAD, 0xBE, 0xEF}

// Message Types
#define MSG_TYPE_TEXT   0
#define MSG_TYPE_BINARY 1
#define MSG_TYPE_JSON   2

struct CustomHeader {
    uint8_t  magic[4];
    uint32_t messageId;
    uint16_t fragIndex;
    uint16_t totalFrags;
    uint16_t dataLen;
    uint16_t crc;
    uint8_t  messageType;     // 0=Text, 1=Binary, 2=JSON
    uint8_t  reserved[3];
};

class CustomBigEspNow {
public:
    CustomBigEspNow();
    bool begin(uint8_t channel = 1);
    
    // Flexible send function
    bool send(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type = MSG_TYPE_TEXT);
    
    uint16_t calcCrc(const uint8_t* buf, size_t len);
    bool sendAck(const uint8_t* peerMac, uint32_t messageId);

private:
    esp_err_t sendFragment(const uint8_t* peerMac, const CustomHeader& hdr, 
                          const uint8_t* payload, size_t payloadLen);
};

extern CustomBigEspNow BigEspNow;

#endif
