#pragma once

#include "Arduino.h"
#include "config_persistence.h"

enum { WIFI_OFF, WIFI_STA, WIFI_AP, WIFI_AP_STA };
enum { WL_CONNECTED = 3, WL_DISCONNECTED = 6 };

// Of fw::network::ScanLease: held by the command, or by another task.
inline bool scanLeased = false, scanElsewhere = false;

struct MockWiFi
{
    int connection = WL_CONNECTED;
    int networks = 1;
    unsigned scans = 0;
    unsigned deletes = 0;

    void disconnect(bool) { assert(!fw::settings::editLocked); connection = WL_DISCONNECTED; }
    void reconnect() { assert(!fw::settings::editLocked); connection = WL_CONNECTED; }
    int status() const { assert(!fw::settings::editLocked); return connection; }
    bool isConnected() const { return status() == WL_CONNECTED; }
    int16_t scanNetworks() { assert(!fw::settings::editLocked && scanLeased); ++scans; return networks; }
    void scanDelete() { assert(!fw::settings::editLocked && scanLeased); ++deletes; }

    // As Arduino 3.3.13: the configured name, also without a connection.
    String SSID(int = 0) const { assert(!fw::settings::editLocked); return "Mock AP"; }
    int RSSI(int = 0) const { assert(!fw::settings::editLocked); return -51; }
    String BSSIDstr(int) const { assert(!fw::settings::editLocked); return "00:11:22:33:44:55"; }
    int channel(int) const { assert(!fw::settings::editLocked); return 6; }
    int encryptionType(int) const { assert(!fw::settings::editLocked); return 3; }
};

inline MockWiFi WiFi;
