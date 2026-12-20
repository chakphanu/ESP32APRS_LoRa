#pragma once

#include "Arduino.h"

enum { WIFI_OFF, WIFI_STA, WIFI_AP, WIFI_AP_STA };
enum { WL_CONNECTED = 3, WL_DISCONNECTED = 6 };

struct MockWiFi
{
    int connection = WL_CONNECTED;
    int networks = 1;
    unsigned scans = 0;
    unsigned deletes = 0;

    void disconnect(bool) { connection = WL_DISCONNECTED; }
    void reconnect() { connection = WL_CONNECTED; }
    int status() const { return connection; }
    int16_t scanNetworks() { ++scans; return networks; }
    void scanDelete() { ++deletes; }

    String SSID(int = 0) const { return "Mock AP"; }
    int RSSI(int = 0) const { return -51; }
    String BSSIDstr(int) const { return "00:11:22:33:44:55"; }
    int channel(int) const { return 6; }
    int encryptionType(int) const { return 3; }
};

inline MockWiFi WiFi;
