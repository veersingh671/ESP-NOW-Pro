#include "CustomBigEspNow.h"
// Declare low-level ESP32 raw TX function
extern "C" esp_err_t esp_wifi_80211_tx(wifi_interface_t ifx, const void *buffer, int len, bool en_sys_seq);

CustomBigEspNow::CustomBigEspNow() {
    // Empty constructor
}

bool CustomBigEspNow::begin(uint8_t channel) {
    Serial.printf("[BigEspNow] Library initialized (channel: %d)\n", channel);
    return true;
}

bool CustomBigEspNow::send(const uint8_t* peerMac, const uint8_t* data, size_t len) {
    static uint32_t nextMessageId = 1;
    uint32_t messageId = nextMessageId++;

    uint16_t totalFrags = (len + MAX_FRAGMENT_SIZE - 1UL) / MAX_FRAGMENT_SIZE;

    Serial.printf("[BigEspNow] Sending %u bytes → %u fragments (MsgID: %lu)\n", 
                  len, totalFrags, messageId);

    for (uint16_t i = 0; i < totalFrags; i++) {
        size_t offset    = i * MAX_FRAGMENT_SIZE;
        size_t remaining = len - offset;
        size_t fragLen   = (remaining < MAX_FRAGMENT_SIZE) ? remaining : MAX_FRAGMENT_SIZE;

        CustomHeader hdr;
        const uint8_t magic[4] = CUSTOM_MAGIC_BYTES;
        memcpy(hdr.magic, magic, 4);

        hdr.messageId  = messageId;
        hdr.fragIndex  = i;
        hdr.totalFrags = totalFrags;
        hdr.dataLen    = static_cast<uint16_t>(fragLen);
        hdr.crc        = calcCrc(data + offset, fragLen);

        esp_err_t err = sendFragment(peerMac, hdr, data + offset, fragLen);
        
        if (err != ESP_OK) {
            Serial.printf("[BigEspNow] Fragment %u/%u failed: %d\n", i + 1, totalFrags, err);
            return false;
        }

        Serial.printf("[BigEspNow] Fragment %u/%u queued OK\n", i + 1, totalFrags);
        delay(8);   // Small gap for air stability
    }

    Serial.println("[BigEspNow] All fragments queued successfully");
    return true;
}

esp_err_t CustomBigEspNow::sendFragment(const uint8_t* peerMac, const CustomHeader& hdr,
                                        const uint8_t* payload, size_t payloadLen) {
    uint8_t frame[24 + sizeof(CustomHeader) + MAX_FRAGMENT_SIZE];
    size_t frameLen = 24 + sizeof(CustomHeader) + payloadLen;

    // 802.11 Non-QoS Data Frame Header
    frame[0] = 0x08;                        // Frame Control: Data
    frame[1] = 0x00;
    frame[2] = 0x00; frame[3] = 0x00;       // Duration

    memcpy(frame + 4,  peerMac, 6);         // Destination Address
    uint8_t ownMac[6];
    esp_wifi_get_mac(WIFI_IF_STA, ownMac);
    memcpy(frame + 10, ownMac, 6);          // Source Address

    memcpy(frame + 16, peerMac, 6);         // BSSID
    frame[22] = 0x00; frame[23] = 0x00;     // Sequence Control

    // Append custom header + payload
    memcpy(frame + 24, &hdr, sizeof(CustomHeader));
    if (payloadLen > 0) {
        memcpy(frame + 24 + sizeof(CustomHeader), payload, payloadLen);
    }

    return esp_wifi_80211_tx(WIFI_IF_STA, frame, static_cast<int>(frameLen), false);
}

uint16_t CustomBigEspNow::calcCrc(const uint8_t* buf, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (uint8_t j = 0; j < 8; j++) {
            crc = (crc & 1) ? ((crc >> 1) ^ 0xA001) : (crc >> 1);
        }
    }
    return crc;
}

bool CustomBigEspNow::sendAck(const uint8_t* peerMac, uint32_t messageId) {
    uint8_t ackData[8] = {0xA1, 0xC4, 0x00, 0x00};  // ACK identifier
    memcpy(ackData + 4, &messageId, 4);

    CustomHeader hdr;
    const uint8_t magic[4] = CUSTOM_MAGIC_BYTES;
    memcpy(hdr.magic, magic, 4);

    hdr.messageId  = messageId;
    hdr.fragIndex  = 0;
    hdr.totalFrags = 1;
    hdr.dataLen    = 8;
    hdr.crc        = calcCrc(ackData, 8);

    esp_err_t err = sendFragment(peerMac, hdr, ackData, 8);
    return (err == ESP_OK);
}

// Global instance
CustomBigEspNow BigEspNow;
