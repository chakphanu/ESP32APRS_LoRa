#pragma once
#include <string>
struct IPAddress
{
    std::string text = "192.0.2.1";
    std::string toString() const { return text; }
};
struct WiFiMock
{
    bool up = true, known = true;
    int lookups = 0;
    std::string server = "192.0.2.1"; // where the name leads
    std::string lan = "192.168.7.20"; // the network of the station
    IPAddress localIP() const { return {lan}; }
    IPAddress subnetMask() const { return {"255.255.255.0"}; }
    bool isConnected() const { return up; }
    bool hostByName(const char *, IPAddress &found) { ++lookups; if (known) found.text = server; return known; }
};
extern WiFiMock WiFi;
