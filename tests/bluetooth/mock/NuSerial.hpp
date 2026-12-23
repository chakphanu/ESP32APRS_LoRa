#pragma once
#include <Arduino.h>
#include <vector>
struct MockNus : MockSerial
{
    bool peer = false;
    bool isConnected() const { return peer; }
    void begin_uuid(const char *, const char *, const char *, unsigned long) {}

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
