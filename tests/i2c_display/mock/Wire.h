#pragma once
#include <cstdint>

class TwoWire {
public:
    void beginTransmission(uint8_t address);
    size_t write(uint8_t value);
    uint8_t endTransmission(bool stop);
};
extern TwoWire Wire;
