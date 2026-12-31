#include "esp-now-pro.h"

#include <esp_system.h>
#include <cstring>
#include <new>

extern "C" esp_err_t esp_wifi_80211_tx(wifi_interface_t ifx, const void* buffer, int len, bool en_sys_seq);

#ifdef ESP_NOW_PRO_DEBUG
  #define ESP_NOW_PRO_LOG(...) Serial.printf(__VA_ARGS__)
#else
  #define ESP_NOW_PRO_LOG(...) ((void)0)
#endif

namespace {
constexpr uint8_t kMagicBytes[4] = ESP_NOW_PRO_MAGIC_BYTES;
constexpr uint8_t kAckMagic0 = 0xA1;
constexpr uint8_t kAckMagic1 = 0xC4;
constexpr size_t kWifiHdrLen = 24;
constexpr size_t kAckPayloadLen = 8;
}  // namespace

EspNowProClass* EspNowProClass::_activeInstance = nullptr;

bool EspNowProClass::MessageKey::operator<(const MessageKey& other) const {
    const int cmp = std::memcmp(senderMac, other.senderMac, 6);
    if (cmp != 0) {
        return cmp < 0;
    }
    return messageId < other.messageId;
}

EspNowProClass::EspNowProClass()
    : _peers{},
      _peerCount(0),
      _ownMac{0},
      _initialized(false),
      _nextMsgId(1),
      _lastMsgId(0),
      _fragmentDelayMs(ESP_NOW_PRO_DEFAULT_FRAG_DELAY),
      _reassemblyTimeoutMs(ESP_NOW_PRO_DEFAULT_TIMEOUT_MS),
      _maxMessageSize(ESP_NOW_PRO_DEFAULT_MAX_MSG_SIZE),
      _rxEnabled(false),
      _filterByDestMac(true),
      _autoAck(false),
      _rxQueue(nullptr),
      _rxStaging(nullptr),
      _receiveCb(nullptr),
      _ackCb(nullptr),
      _reassemblyMap() {}

EspNowProClass::~EspNowProClass() {
    end();
}

bool EspNowProClass::begin(uint8_t channel) {
    if (channel < 1 || channel > 14) {
        ESP_NOW_PRO_LOG("[esp-now-pro] Invalid channel: %u\n", (unsigned)channel);
        return false;
    }

    if (!WiFi.mode(WIFI_STA)) {
        ESP_NOW_PRO_LOG("[esp-now-pro] Failed to set WIFI_STA mode\n");
        return false;
    }

    // Disconnect from any AP without powering down the STA radio
    WiFi.disconnect(false);
    esp_wifi_set_ps(WIFI_PS_NONE);

    if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
        ESP_NOW_PRO_LOG("[esp-now-pro] Failed to set channel: %u\n", (unsigned)channel);
        return false;
    }

    if (esp_wifi_get_mac(WIFI_IF_STA, _ownMac) != ESP_OK) {
        ESP_NOW_PRO_LOG("[esp-now-pro] Failed to read STA MAC\n");
        return false;
    }

    const uint32_t rnd = esp_random();
    _nextMsgId = (rnd == 0) ? 1 : rnd;
    _initialized = true;

    ESP_NOW_PRO_LOG("[esp-now-pro] Initialized (channel: %u)\n", (unsigned)channel);
    return true;
}

void EspNowProClass::end() {
    disableReceive();
    clearReassemblyMap();
    clearPeers();
    _initialized = false;
}

bool EspNowProClass::isBroadcastMac(const uint8_t* mac) {
    if (mac == nullptr) {
        return false;
    }
    for (size_t i = 0; i < 6; ++i) {
        if (mac[i] != 0xFF) {
            return false;
        }
    }
    return true;
}

bool EspNowProClass::isValidMac(const uint8_t* mac) {
    if (mac == nullptr) {
        return false;
    }
    for (size_t i = 0; i < 6; ++i) {
        if (mac[i] != 0x00) {
            return true;
        }
    }
    return false;
}

bool EspNowProClass::addPeer(const uint8_t* mac) {
    if (!isValidMac(mac)) {
        return false;
    }
    if (hasPeer(mac)) {
        return true;
    }
    if (_peerCount >= ESP_NOW_PRO_MAX_PEERS) {
        ESP_NOW_PRO_LOG("[esp-now-pro] Peer list full (max %u)\n", (unsigned)ESP_NOW_PRO_MAX_PEERS);
        return false;
    }

    std::memcpy(_peers[_peerCount].mac, mac, 6);
    _peerCount++;
    ESP_NOW_PRO_LOG("[Peer] Added: %02X:%02X:%02X:%02X:%02X:%02X\n",
                    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return true;
}

bool EspNowProClass::removePeer(const uint8_t* mac) {
    if (!isValidMac(mac)) {
        return false;
    }
    for (size_t i = 0; i < _peerCount; ++i) {
        if (std::memcmp(_peers[i].mac, mac, 6) == 0) {
            for (size_t j = i; j + 1 < _peerCount; ++j) {
                _peers[j] = _peers[j + 1];
            }
            _peerCount--;
            ESP_NOW_PRO_LOG("[Peer] Removed: %02X:%02X:%02X:%02X:%02X:%02X\n",
                            mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            return true;
        }
    }
    return false;
}

bool EspNowProClass::hasPeer(const uint8_t* mac) const {
    if (!isValidMac(mac)) {
        return false;
    }
    for (size_t i = 0; i < _peerCount; ++i) {
        if (std::memcmp(_peers[i].mac, mac, 6) == 0) {
            return true;
        }
    }
    return false;
}

size_t EspNowProClass::peerCount() const {
    return _peerCount;
}

void EspNowProClass::clearPeers() {
    _peerCount = 0;
}

bool EspNowProClass::sendToPeer(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type) {
    if (data == nullptr || len == 0) {
        return false;
    }

    if (peerMac == nullptr) {
        if (_peerCount == 0) {
            return false;
        }
        bool allOk = true;
        for (size_t i = 0; i < _peerCount; ++i) {
            if (!send(_peers[i].mac, data, len, type)) {
                allOk = false;
            }
        }
        return allOk;
    }

    if (!hasPeer(peerMac)) {
        ESP_NOW_PRO_LOG("[esp-now-pro] Target peer not registered\n");
        return false;
    }
    return send(peerMac, data, len, type);
}

bool EspNowProClass::send(const uint8_t* peerMac, const uint8_t* data, size_t len, uint8_t type) {
    const uint32_t msgId = _nextMsgId++;
    if (_nextMsgId == 0) {
        _nextMsgId = 1;
    }
    return sendWithId(peerMac, data, len, msgId, type);
}

bool EspNowProClass::sendWithId(const uint8_t* peerMac, const uint8_t* data, size_t len, uint32_t msgId, uint8_t type) {
    if (!isValidMac(peerMac) || data == nullptr || len == 0) {
        return false;
    }

    const size_t totalFragsSize = (len - 1) / ESP_NOW_PRO_MAX_FRAGMENT_SIZE + 1;
    if (totalFragsSize > UINT16_MAX) {
        return false;
    }

    const uint16_t totalFrags = static_cast<uint16_t>(totalFragsSize);
    _lastMsgId = msgId;

    ESP_NOW_PRO_LOG("[TX] %u bytes -> %u fragments | MsgID:%lu | Type:%u\n",
                    (unsigned)len, (unsigned)totalFrags, (unsigned long)msgId, (unsigned)type);

    for (uint16_t i = 0; i < totalFrags; ++i) {
        const size_t offset = static_cast<size_t>(i) * ESP_NOW_PRO_MAX_FRAGMENT_SIZE;
        const size_t remaining = len - offset;
        const size_t fragLen = (remaining < ESP_NOW_PRO_MAX_FRAGMENT_SIZE) ? remaining : ESP_NOW_PRO_MAX_FRAGMENT_SIZE;

        EspNowProHeader hdr;
        std::memcpy(hdr.magic, kMagicBytes, 4);
        hdr.messageId = msgId;
        hdr.fragIndex = i;
        hdr.totalFrags = totalFrags;
        hdr.dataLen = static_cast<uint16_t>(fragLen);
        hdr.crc = calcCrc(data + offset, fragLen);
        hdr.messageType = type;
        std::memset(hdr.reserved, 0, sizeof(hdr.reserved));

        if (sendFragment(peerMac, hdr, data + offset, fragLen) != ESP_OK) {
            return false;
        }

        if ((i + 1) < totalFrags && _fragmentDelayMs > 0) {
            delay(_fragmentDelayMs);
        }
    }
    return true;
}

uint32_t EspNowProClass::getLastMessageId() const {
    return _lastMsgId;
}

bool EspNowProClass::ensureOwnMac(uint8_t* outMac) {
    if (outMac == nullptr) {
        return false;
    }
    if (_initialized && isValidMac(_ownMac)) {
        std::memcpy(outMac, _ownMac, 6);
        return true;
    }
    uint8_t mac[6] = {0};
    if (esp_wifi_get_mac(WIFI_IF_STA, mac) != ESP_OK || !isValidMac(mac)) {
        return false;
    }
    std::memcpy(_ownMac, mac, 6);
    std::memcpy(outMac, mac, 6);
    return true;
}

esp_err_t EspNowProClass::sendFragment(const uint8_t* peerMac, const EspNowProHeader& hdr,
                                       const uint8_t* payload, size_t payloadLen) {
    if (!isValidMac(peerMac) || payloadLen > ESP_NOW_PRO_MAX_FRAGMENT_SIZE) {
        return ESP_ERR_INVALID_ARG;
    }
    if (payloadLen > 0 && payload == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t ownMac[6] = {0};
    if (!ensureOwnMac(ownMac)) {
        return ESP_ERR_WIFI_NOT_INIT;
    }

    uint8_t frame[kWifiHdrLen + sizeof(EspNowProHeader) + ESP_NOW_PRO_MAX_FRAGMENT_SIZE];
    const size_t frameLen = kWifiHdrLen + sizeof(EspNowProHeader) + payloadLen;

    frame[0] = 0x08;
    frame[1] = 0x00;
    frame[2] = 0x00;
    frame[3] = 0x00;
    std::memcpy(frame + 4, peerMac, 6);
    std::memcpy(frame + 10, ownMac, 6);
    std::memcpy(frame + 16, peerMac, 6);
    frame[22] = 0x00;
    frame[23] = 0x00;

    std::memcpy(frame + kWifiHdrLen, &hdr, sizeof(EspNowProHeader));
    if (payloadLen > 0) {
        std::memcpy(frame + kWifiHdrLen + sizeof(EspNowProHeader), payload, payloadLen);
    }

    return esp_wifi_80211_tx(WIFI_IF_STA, frame, static_cast<int>(frameLen), true);
}

uint16_t EspNowProClass::calcCrc(const uint8_t* buf, size_t len) const {
    if (buf == nullptr || len == 0) {
        return 0xFFFF;
    }
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= buf[i];
        for (uint8_t j = 0; j < 8; ++j) {
            crc = (crc & 1) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001) : static_cast<uint16_t>(crc >> 1);
        }
    }
    return crc;
}

bool EspNowProClass::sendAck(const uint8_t* peerMac, uint32_t messageId) {
    if (!isValidMac(peerMac)) {
        return false;
    }

    uint8_t ackData[kAckPayloadLen] = {kAckMagic0, kAckMagic1, 0x00, 0x00};
    std::memcpy(ackData + 4, &messageId, sizeof(messageId));

    EspNowProHeader hdr;
    std::memcpy(hdr.magic, kMagicBytes, 4);
    hdr.messageId = messageId;
    hdr.fragIndex = 0;
    hdr.totalFrags = 1;
    hdr.dataLen = kAckPayloadLen;
    hdr.crc = calcCrc(ackData, kAckPayloadLen);
    hdr.messageType = ESP_NOW_PRO_MSG_ACK;
    std::memset(hdr.reserved, 0, sizeof(hdr.reserved));

    return sendFragment(peerMac, hdr, ackData, kAckPayloadLen) == ESP_OK;
}

bool EspNowProClass::enableReceive(bool filterByDestinationMac) {
    uint8_t ownMac[6] = {0};
    if (!ensureOwnMac(ownMac)) {
        return false;
    }

    disableReceive();

    _rxQueue = xQueueCreate(ESP_NOW_PRO_RX_QUEUE_LEN, sizeof(RxPacketItem));
    if (_rxQueue == nullptr) {
        return false;
    }

    _rxStaging = new (std::nothrow) RxPacketItem();
    if (_rxStaging == nullptr) {
        vQueueDelete(_rxQueue);
        _rxQueue = nullptr;
        return false;
    }

    _filterByDestMac = filterByDestinationMac;
    _activeInstance = this;
    _rxEnabled = true;

    wifi_promiscuous_filter_t filter = {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_DATA;
    esp_wifi_set_promiscuous_filter(&filter);

    if (esp_wifi_set_promiscuous(true) != ESP_OK ||
        esp_wifi_set_promiscuous_rx_cb(&EspNowProClass::promiscuousRxCallback) != ESP_OK) {
        disableReceive();
        return false;
    }

    return true;
}

void EspNowProClass::disableReceive() {
    _rxEnabled = false;
    if (_activeInstance == this) {
        esp_wifi_set_promiscuous_rx_cb(nullptr);
        esp_wifi_set_promiscuous(false);
        delay(5);
        _activeInstance = nullptr;
    }
    if (_rxQueue != nullptr) {
        vQueueDelete(_rxQueue);
        _rxQueue = nullptr;
    }
    if (_rxStaging != nullptr) {
        delete _rxStaging;
        _rxStaging = nullptr;
    }
}

void EspNowProClass::promiscuousRxCallback(void* buf, wifi_promiscuous_pkt_type_t type) {
    EspNowProClass* inst = _activeInstance;
    if (inst == nullptr || !inst->_rxEnabled || inst->_rxQueue == nullptr || inst->_rxStaging == nullptr) {
        return;
    }
    if (type != WIFI_PKT_DATA || buf == nullptr) {
        return;
    }

    const wifi_promiscuous_pkt_t* pkt = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    if (pkt->rx_ctrl.rx_state != 0) {
        return;
    }
    if (pkt->rx_ctrl.sig_len < kWifiHdrLen + sizeof(EspNowProHeader)) {
        return;
    }

    const uint8_t* frame = pkt->payload;
    if (frame[0] != 0x08) {
        return;
    }

    if (inst->_filterByDestMac) {
        const uint8_t* destMac = frame + 4;
        if (std::memcmp(destMac, inst->_ownMac, 6) != 0 && !isBroadcastMac(destMac)) {
            return;
        }
    }

    EspNowProHeader hdr;
    std::memcpy(&hdr, frame + kWifiHdrLen, sizeof(EspNowProHeader));

    if (std::memcmp(hdr.magic, kMagicBytes, 4) != 0) {
        return;
    }
    if (hdr.dataLen > ESP_NOW_PRO_MAX_FRAGMENT_SIZE) {
        return;
    }
    if (pkt->rx_ctrl.sig_len < kWifiHdrLen + sizeof(EspNowProHeader) + hdr.dataLen) {
        return;
    }

    const uint8_t* payload = frame + kWifiHdrLen + sizeof(EspNowProHeader);
    if (inst->calcCrc(payload, hdr.dataLen) != hdr.crc) {
        return;
    }

    if (hdr.messageType == ESP_NOW_PRO_MSG_ACK) {
        if (hdr.totalFrags != 1 || hdr.fragIndex != 0 || hdr.dataLen < kAckPayloadLen) {
            return;
        }
        if (payload[0] != kAckMagic0 || payload[1] != kAckMagic1) {
            return;
        }
    } else {
        if (hdr.totalFrags == 0 || hdr.fragIndex >= hdr.totalFrags || hdr.dataLen == 0) {
            return;
        }
        if (hdr.fragIndex + 1 < hdr.totalFrags && hdr.dataLen != ESP_NOW_PRO_MAX_FRAGMENT_SIZE) {
            return;
        }
    }

    RxPacketItem* item = inst->_rxStaging;
    std::memcpy(item->senderMac, frame + 10, 6);
    item->hdr = hdr;
    if (hdr.dataLen > 0) {
        std::memcpy(item->payload, payload, hdr.dataLen);
    }

    xQueueSend(inst->_rxQueue, item, 0);
}

void EspNowProClass::update() {
    if (_rxQueue != nullptr) {
        RxPacketItem item;
        while (xQueueReceive(_rxQueue, &item, 0) == pdTRUE) {
            processRxItem(item);
        }
    }
    cleanupExpiredMessages();
}

void EspNowProClass::processRxItem(const RxPacketItem& item) {
    if (item.hdr.messageType == ESP_NOW_PRO_MSG_ACK) {
        uint32_t ackMsgId = 0;
        std::memcpy(&ackMsgId, item.payload + 4, sizeof(ackMsgId));
        if (_ackCb) {
            _ackCb(item.senderMac, ackMsgId);
        }
        return;
    }

    const size_t maxBytes = static_cast<size_t>(item.hdr.totalFrags) * ESP_NOW_PRO_MAX_FRAGMENT_SIZE;
    if (maxBytes > _maxMessageSize) {
        return;
    }

    MessageKey key;
    std::memcpy(key.senderMac, item.senderMac, 6);
    key.messageId = item.hdr.messageId;

    auto it = _reassemblyMap.find(key);
    if (it == _reassemblyMap.end()) {
        if (_reassemblyMap.size() >= ESP_NOW_PRO_MAX_PENDING_MSGS) {
            cleanupExpiredMessages();
            if (_reassemblyMap.size() >= ESP_NOW_PRO_MAX_PENDING_MSGS) {
                return;
            }
        }

        ReassemblyEntry entry;
        entry.data = new (std::nothrow) uint8_t[maxBytes];
        if (entry.data == nullptr) {
            return;
        }
        entry.capacity = maxBytes;
        entry.totalFrags = item.hdr.totalFrags;
        entry.messageType = item.hdr.messageType;
        entry.lastSeen = millis();
        entry.fragBitmap.assign((item.hdr.totalFrags + 7U) / 8U, 0);

        auto inserted = _reassemblyMap.emplace(key, std::move(entry));
        it = inserted.first;
    } else {
        if (it->second.totalFrags != item.hdr.totalFrags ||
            it->second.messageType != item.hdr.messageType) {
            return;
        }
    }

    ReassemblyEntry& msg = it->second;
    msg.lastSeen = millis();

    const size_t byteIdx = item.hdr.fragIndex / 8U;
    const uint8_t bitMask = static_cast<uint8_t>(1U << (item.hdr.fragIndex % 8U));
    if ((msg.fragBitmap[byteIdx] & bitMask) != 0) {
        return;  // Duplicate fragment
    }

    const size_t offset = static_cast<size_t>(item.hdr.fragIndex) * ESP_NOW_PRO_MAX_FRAGMENT_SIZE;
    if (offset + item.hdr.dataLen > msg.capacity) {
        return;
    }

    msg.fragBitmap[byteIdx] |= bitMask;
    std::memcpy(msg.data + offset, item.payload, item.hdr.dataLen);
    msg.receivedFrags++;

    const size_t endOffset = offset + item.hdr.dataLen;
    if (endOffset > msg.actualLength) {
        msg.actualLength = endOffset;
    }

    if (msg.receivedFrags == msg.totalFrags) {
        uint8_t* completedData = msg.data;
        const size_t completedLen = msg.actualLength;
        const uint8_t msgType = msg.messageType;
        msg.data = nullptr;
        _reassemblyMap.erase(it);

        if (_autoAck) {
            sendAck(key.senderMac, key.messageId);
        }

        if (_receiveCb) {
            _receiveCb(key.senderMac, key.messageId, msgType, completedData, completedLen);
        }

        delete[] completedData;
    }
}

void EspNowProClass::cleanupExpiredMessages() {
    if (_reassemblyMap.empty()) {
        return;
    }
    const uint32_t now = millis();
    for (auto it = _reassemblyMap.begin(); it != _reassemblyMap.end();) {
        if ((now - it->second.lastSeen) > _reassemblyTimeoutMs) {
            delete[] it->second.data;
            it = _reassemblyMap.erase(it);
        } else {
            ++it;
        }
    }
}

void EspNowProClass::clearReassemblyMap() {
    for (auto& kv : _reassemblyMap) {
        delete[] kv.second.data;
    }
    _reassemblyMap.clear();
}

void EspNowProClass::onReceive(EspNowProReceiveCallback cb) {
    _receiveCb = cb;
}

void EspNowProClass::onAck(EspNowProAckCallback cb) {
    _ackCb = cb;
}

void EspNowProClass::setAutoAck(bool enabled) {
    _autoAck = enabled;
}

void EspNowProClass::setFragmentDelay(uint16_t delayMs) {
    _fragmentDelayMs = delayMs;
}

void EspNowProClass::setReassemblyTimeout(uint32_t timeoutMs) {
    _reassemblyTimeoutMs = timeoutMs;
}

void EspNowProClass::setMaxMessageSize(size_t maxBytes) {
    _maxMessageSize = maxBytes;
}

bool EspNowProClass::getOwnMac(uint8_t* outMac) const {
    if (outMac == nullptr || !isValidMac(_ownMac)) {
        return false;
    }
    std::memcpy(outMac, _ownMac, 6);
    return true;
}

EspNowProClass EspNowPro;
