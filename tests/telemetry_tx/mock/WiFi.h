#pragma once

struct MockWiFi
{
    bool isConnected() const { return false; }
    int RSSI() const { return 0; }
};
inline MockWiFi WiFi;
