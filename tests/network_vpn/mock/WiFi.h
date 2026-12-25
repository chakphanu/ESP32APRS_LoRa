#pragma once
#include <string>
struct IPAddress
{
    std::string toString() const { return "192.0.2.1"; }
};
struct WiFiMock
{
    bool isConnected() const { return true; }
    bool hostByName(const char *, IPAddress &) const { return true; }
};
extern WiFiMock WiFi;
