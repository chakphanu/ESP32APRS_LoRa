#pragma once
#include <Arduino.h>
#include <cassert>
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
    uint32_t session = 0;
    uint32_t inputSession() const { return session; }
    int readForSession(uint32_t expected) { return session == expected ? read() : -1; }
    bool peer = false;
    bool isConnected() const { return peer; }
    int starts = 0;
    bool protectedService = false; // What the characteristics were made with.
    void begin_uuid(const char *, const char *, const char *, unsigned long)
    {
        // As the library, which throws.
        assert(!NimBLEDevice::createServer()->present);
        NimBLEDevice::server->present = true;
        NimBLEDevice::server->advertiseAgain = NimBLEDevice::advertising = true;
        assert(!settingsHeld); // Not under the lock of the settings.
        ++starts;
        protectedService = NordicUARTService::requireAuthentication;
    }

    int disconnects = 0;
    void disconnect() { ++disconnects; }
    void stop() { NimBLEDevice::server->removed = true; }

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
