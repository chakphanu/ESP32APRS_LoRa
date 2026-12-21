#pragma once
#include <cstdint>

class TwoWire {
public:
    void beginTransmission(uint8_t address);
    uint8_t endTransmission(bool stop);
};
extern TwoWire Wire;
