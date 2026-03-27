#include "CustomBigEspNow.h"

extern "C" esp_err_t esp_wifi_80211_tx(wifi_interface_t ifx, const void *buffer, int len, bool en_sys_seq);

CustomBigEspNow::CustomBigEspNow() {}

bool CustomBigEspNow::begin(uint8_t channel) {
    Serial.printf("[BigEspNow] Library initialized (channel: %d)\n", channel);
    return true;
}

// ====================== AUTO ID SEND ======================
bool CustomBigEspNow::send(const uint8_t* peerMac,
                          const uint8_t* data,
                          size_t len,
                          uint8_t type) {

    static uint32_t nextMessageId = 1;
    return sendWithId(peerMac, data, len, nextMessageId++, type);
}

// ====================== CONTROLLED ID SEND ======================
bool CustomBigEspNow::sendWithId(const uint8_t* peerMac,
                                const uint8_t* data,
                                size_t len,
                                uint32_t messageId,
                                uint8_t type) {

    uint16_t totalFrags = (len + MAX_FRAGMENT_SIZE - 1UL) / MAX_FRAGMENT_SIZE;

    Serial.printf("[TX] Sending %u bytes → %u fragments | MsgID: %lu | Type:%d\n",
                  len, totalFrags, messageId, type);

    for (uint16_t i = 0; i < totalFrags; i++) {

        size_t offset = i * MAX_FRAGMENT_SIZE;
        size_t fragLen = (len - offset < MAX_FRAGMENT_SIZE)
                         ? (len - offset)
                         : MAX_FRAGMENT_SIZE;

        CustomHeader hdr;
        const uint8_t magic[4] = CUSTOM_MAGIC_BYTES;
        memcpy(hdr.magic, magic, 4);

        hdr.messageId   = messageId;
        hdr.fragIndex   = i;
        hdr.totalFrags  = totalFrags;
        hdr.dataLen     = (uint16_t)fragLen;
        hdr.crc         = calcCrc(data + offset, fragLen);
        hdr.messageType = type;

        memset(hdr.reserved, 0, sizeof(hdr.reserved));

        esp_err_t err = sendFragment(peerMac, hdr, data + offset, fragLen);
        if (err != ESP_OK) {
            Serial.printf("[TX] Fragment %u/%u failed: %d\n", i + 1, totalFrags, err);
            return false;
        }

        delay(5); // optimized delay
    }

    Serial.println("[TX] All fragments sent");
    return true;
}

// ====================== LOW LEVEL TX ======================
esp_err_t CustomBigEspNow::sendFragment(const uint8_t* peerMac,
                                        const CustomHeader& hdr,
                                        const uint8_t* payload,
                                        size_t payloadLen) {

    uint8_t frame[24 + sizeof(CustomHeader) + MAX_FRAGMENT_SIZE];
    size_t frameLen = 24 + sizeof(CustomHeader) + payloadLen;

    // 802.11 header
    frame[0] = 0x08; frame[1] = 0x00;
    frame[2] = 0x00; frame[3] = 0x00;

    memcpy(frame + 4, peerMac, 6);

    uint8_t ownMac[6];
    esp_wifi_get_mac(WIFI_IF_STA, ownMac);

    memcpy(frame + 10, ownMac, 6);
    memcpy(frame + 16, peerMac, 6);

    frame[22] = 0x00;
    frame[23] = 0x00;

    // Copy header + payload
    memcpy(frame + 24, &hdr, sizeof(CustomHeader));

    if (payloadLen > 0) {
        memcpy(frame + 24 + sizeof(CustomHeader), payload, payloadLen);
    }

    return esp_wifi_80211_tx(WIFI_IF_STA, frame, (int)frameLen, false);
}

// ====================== CRC ======================
uint16_t CustomBigEspNow::calcCrc(const uint8_t* buf, size_t len) {
    uint16_t crc = 0xFFFF;

    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];

        for (uint8_t j = 0; j < 8; j++) {
            crc = (crc & 1)
                ? ((crc >> 1) ^ 0xA001)
                : (crc >> 1);
        }
    }

    return crc;
}

// ====================== ACK ======================
bool CustomBigEspNow::sendAck(const uint8_t* peerMac, uint32_t messageId) {

    uint8_t ackData[8] = {0xA1, 0xC4, 0x00, 0x00};
    memcpy(ackData + 4, &messageId, 4);

    CustomHeader hdr;
    const uint8_t magic[4] = CUSTOM_MAGIC_BYTES;
    memcpy(hdr.magic, magic, 4);

    hdr.messageId   = messageId;
    hdr.fragIndex   = 0;
    hdr.totalFrags  = 1;
    hdr.dataLen     = 8;
    hdr.crc         = calcCrc(ackData, 8);
    hdr.messageType = MSG_TYPE_ACK;

    memset(hdr.reserved, 0, sizeof(hdr.reserved));

    return sendFragment(peerMac, hdr, ackData, 8) == ESP_OK;
}

// ====================== GLOBAL ======================
CustomBigEspNow BigEspNow;
