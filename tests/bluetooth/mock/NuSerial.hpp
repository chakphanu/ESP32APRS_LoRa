#pragma once
#include <Arduino.h>
#include <vector>
#include "NimBLEDevice.h"
// The library sends and protects, see nus_service.cpp. Here only what the port asks of it.
struct NordicUARTService
{
    static inline bool requireAuthentication = false;
    static bool serves(uint16_t peer)
    {
        const auto &paired = NimBLEDevice::server->paired;
        return !requireAuthentication || (peer < paired.size() && paired[peer]);
    }
};
struct MockNus : MockSerial
{
    bool peer = false;
    bool isConnected() const { return peer; }
    int starts = 0;
    bool protectedService = false; // What the characteristics were made with.
    void begin_uuid(const char *, const char *, const char *, unsigned long)
    {
        ++starts;
        protectedService = NordicUARTService::requireAuthentication;
    }

    std::vector<std::string> parts; // What each notification carried.
    unsigned room = ~0u;            // Notifications until the stack has no buffer left.
    size_t write(uint8_t byte) override { return write(&byte, 1); }
    size_t write(const uint8_t *data, size_t size) override
    {
        if (!room)
            return 0;
        --room;
        parts.emplace_back(reinterpret_cast<const char *>(data), size);
        return MockSerial::write(data, size);
    }
};
extern MockNus &NuSerial;
