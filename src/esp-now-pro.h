#ifndef ESP_NOW_PRO_H
#define ESP_NOW_PRO_H

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

#define ESP_NOW_PRO_MAX_FRAGMENT_SIZE     1100
#define ESP_NOW_PRO_MAGIC_BYTES           {0xDE, 0xAD, 0xBE, 0xEF}

#define ESP_NOW_PRO_MSG_TEXT              0
#define ESP_NOW_PRO_MSG_BINARY            1
#define ESP_NOW_PRO_MSG_JSON              2
#define ESP_NOW_PRO_MSG_ACK               255

#define ESP_NOW_PRO_MAX_PEERS             20
#define ESP_NOW_PRO_DEFAULT_FRAG_DELAY    6
#define ESP_NOW_PRO_DEFAULT_TIMEOUT_MS    15000
#define ESP_NOW_PRO_DEFAULT_MAX_MSG_SIZE  131072
#define ESP_NOW_PRO_MAX_PENDING_MSGS      16
#define ESP_NOW_PRO_RX_QUEUE_LEN          12

struct __attribute__((packed)) EspNowProHeader {
    uint8_t  magic[4];
    uint32_t messageId;
    uint16_t fragIndex;
    uint16_t totalFrags;
    uint16_t dataLen;
    uint16_t crc;
    uint8_t  messageType;
    uint8_t  reserved[3];
};

static_assert(sizeof(EspNowProHeader) == 20, "EspNowProHeader must be 20 bytes");

using EspNowProReceiveCallback = std::function<void(
    const uint8_t* senderMac,
    uint32_t messageId,
    uint8_t messageType,
    const uint8_t* data,
    size_t len)>;

using EspNowProAckCallback = std::function<void(
    const uint8_t* senderMac,
    uint32_t messageId)>;

class EspNowProClass {
public:
    EspNowProClass();
    ~EspNowProClass();

    bool begin(uint8_t channel = 1);
    void end();

    // === Multiple Peer Support ===
    bool addPeer(const uint8_t* mac);
    bool removePeer(const uint8_t* mac);
    bool hasPeer(const uint8_t* mac) const;
    size_t peerCount() const;
    void clearPeers();
    bool sendToPeer(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type = ESP_NOW_PRO_MSG_TEXT);

    // === Direct Send API ===
    bool send(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type = ESP_NOW_PRO_MSG_TEXT);
    bool sendWithId(const uint8_t* peerMac, const uint8_t* data, size_t len, uint32_t msgId, uint8_t type = ESP_NOW_PRO_MSG_TEXT);
    uint32_t getLastMessageId() const;

    // === Integrity & ACK ===
    uint16_t calcCrc(const uint8_t* buf, size_t len) const;
    bool sendAck(const uint8_t* peerMac, uint32_t messageId);

    // === Safe Receive & Reassembly ===
    bool enableReceive(bool filterByDestinationMac = true);
    void disableReceive();
    void update();

    void onReceive(EspNowProReceiveCallback cb);
    void onAck(EspNowProAckCallback cb);
    void setAutoAck(bool enabled);

    // === Configuration & Utilities ===
    void setFragmentDelay(uint16_t delayMs);
    void setReassemblyTimeout(uint32_t timeoutMs);
    void setMaxMessageSize(size_t maxBytes);
    bool getOwnMac(uint8_t* outMac) const;

    static bool isBroadcastMac(const uint8_t* mac);
    static bool isValidMac(const uint8_t* mac);

private:
    struct PeerEntry {
        uint8_t mac[6];
    };

    struct RxPacketItem {
        uint8_t senderMac[6];
        EspNowProHeader hdr;
        uint8_t payload[ESP_NOW_PRO_MAX_FRAGMENT_SIZE];
    };

    struct MessageKey {
        uint8_t senderMac[6];
        uint32_t messageId;

        bool operator<(const MessageKey& other) const;
    };

    struct ReassemblyEntry {
        uint8_t* data = nullptr;
        size_t capacity = 0;
        size_t actualLength = 0;
        uint16_t totalFrags = 0;
        uint16_t receivedFrags = 0;
        uint8_t messageType = 0;
        uint32_t lastSeen = 0;
        std::vector<uint8_t> fragBitmap;
    };

    PeerEntry _peers[ESP_NOW_PRO_MAX_PEERS];
    size_t _peerCount;

    uint8_t _ownMac[6];
    bool _initialized;
    uint32_t _nextMsgId;
    uint32_t _lastMsgId;

    uint16_t _fragmentDelayMs;
    uint32_t _reassemblyTimeoutMs;
    size_t _maxMessageSize;

    bool _rxEnabled;
    bool _filterByDestMac;
    bool _autoAck;
    QueueHandle_t _rxQueue;
    RxPacketItem* _rxStaging;

    EspNowProReceiveCallback _receiveCb;
    EspNowProAckCallback _ackCb;
    std::map<MessageKey, ReassemblyEntry> _reassemblyMap;

    static EspNowProClass* _activeInstance;
    static void promiscuousRxCallback(void* buf, wifi_promiscuous_pkt_type_t type);

    esp_err_t sendFragment(const uint8_t* peerMac, const EspNowProHeader& hdr,
                           const uint8_t* payload, size_t payloadLen);
    bool ensureOwnMac(uint8_t* outMac);
    void processRxItem(const RxPacketItem& item);
    void cleanupExpiredMessages();
    void clearReassemblyMap();
};

extern EspNowProClass EspNowPro;

#endif
