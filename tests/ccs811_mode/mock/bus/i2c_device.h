#pragma once

#include <Adafruit_I2CDevice.h>

namespace fw::bus {
class I2cVendorLease {
public:
    explicit I2cVendorLease(uint8_t address) : address_(address) {}
    uint8_t address() const { return address_; }
    TwoWire *wire() const { return &Wire; }
private:
    uint8_t address_;
};
} // namespace fw::bus
