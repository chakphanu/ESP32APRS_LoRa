#pragma once
#include <string>
struct IPAddress
{
    std::string toString() const { return "192.0.2.1"; }
};
struct WiFiMock
{
    bool up = true, known = true;
    int lookups = 0;
    bool isConnected() const { return up; }
    bool hostByName(const char *, IPAddress &) { ++lookups; return known; }
};
extern WiFiMock WiFi;
