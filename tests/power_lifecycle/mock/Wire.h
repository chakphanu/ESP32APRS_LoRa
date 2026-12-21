#pragma once

#ifdef NAWS4
#include <cstdint>
using byte = uint8_t;
struct FakeWire
{
    void begin(int, int, int) {}
    void beginTransmission(int) {}
    byte endTransmission() { return 0; }
};
extern FakeWire Wire;
#endif
