#pragma once
#include <cstdint>
#include <cstring>
#include <string>
struct WiFiMock
{
    std::string ssid;
    bool isConnected() const { return !ssid.empty(); }
    std::string SSID() const { return ssid; }
    int localIP() const { return 0; }
    void macAddress(uint8_t *mac) const { std::memcpy(mac, "\x0A\xBC\x00\x01\xFE\x7F", 6); }
};
inline WiFiMock WiFi;
