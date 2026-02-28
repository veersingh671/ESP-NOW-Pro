# CustomBigEspNow

# CustomBigEspNow - ESP32 Library for Large Payload Transfers over Raw 802.11 Frames

**A custom Arduino/ESP32 library that mimics ESP-NOW behavior but removes the 250-byte limit by using raw 802.11 data frames + application-level fragmentation.**

This library allows you to send **arbitrarily large messages** (kilobytes or even megabytes) between ESP32 devices without a Wi-Fi router, using direct peer-to-peer communication on 2.4 GHz.

Current status (Feb 2026):  
- Sending with fragmentation works  
- Receiver can detect and log incoming fragments in promiscuous mode  
- Reassembly + reliability (ACKs, retransmissions) → planned / in progress

## Features

- Payload size: **effectively unlimited** (limited only by RAM & time-on-air)  
- Per-fragment payload: up to ~1400 bytes (safe value)  
- Uses **raw 802.11 data frames** via `esp_wifi_80211_tx()`  
- Simple 16-byte custom header per fragment (magic, message ID, fragment index, total fragments, length, CRC16)  
- Broadcast or unicast support  
- No dependency on official ESP-NOW (v1 or v2)  
- Works in Arduino IDE with ESP32 core 3.x  
- Promiscuous mode receiver example included

## Why this library?

Official ESP-NOW limitations:
- v1 → 250 bytes max  
- v2 → ~1470 bytes max (still not available in Arduino-ESP32 as of 2026)  

This library bypasses both by:
1. Using raw 802.11 non-QoS data frames  
2. Splitting large messages into fragments at the application level  
3. Adding simple header + per-fragment CRC

## Installation

1. Download or clone this repository
2. Rename the folder to `CustomBigEspNow` (important!)
3. Copy the folder to your Arduino libraries directory:



