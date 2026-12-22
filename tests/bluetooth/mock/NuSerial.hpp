#pragma once
#include <Arduino.h>
struct MockNus : MockSerial
{
    bool peer = false;
    bool isConnected() const { return peer; }
    void begin_uuid(const char *, const char *, const char *, unsigned long) {}
};
extern MockNus &NuSerial;
