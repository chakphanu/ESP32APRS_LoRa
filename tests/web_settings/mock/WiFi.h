#pragma once
#include <cstdint>
#include <cstring>
struct WiFiMock
{
    int localIP() const { return 0; }
    void macAddress(uint8_t *mac) const { std::memcpy(mac, "\x0A\xBC\x00\x01\xFE\x7F", 6); }
};
inline WiFiMock WiFi;
