#pragma once
#include "Arduino.h"

using arduino_event_id_t = int;
using arduino_event_info_t = int;
using network_event_handle_t = unsigned;
constexpr unsigned ESP_NETIF_CONNECTED_BIT = 1;

class IPAddress
{
public:
    bool google = false;
    void fromString(const char *) { google = true; }
    String toString() const { return "mock"; }
};

class NetworkInterface
{
public:
    bool started() const;
    bool connected() const;
    bool linkUp() const { return true; }
    IPAddress localIP() const { return {}; }
    bool waitStatusBits(unsigned bit, unsigned ms) const;
};
