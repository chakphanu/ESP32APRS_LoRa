#pragma once
#include <cstdint>

using byte = uint8_t;
class TwoWire {
public:
    explicit constexpr TwoWire(uint8_t controller) : controller_(controller) {}
    bool begin(int sda, int scl, uint32_t clock = 0);
    uint32_t getClock();
    uint16_t getTimeOut() { return 50; }
    void beginTransmission(int address);
    uint8_t endTransmission();
    uint8_t controller() const { return controller_; }
private:
    uint8_t controller_;
};
extern TwoWire Wire, Wire1;
