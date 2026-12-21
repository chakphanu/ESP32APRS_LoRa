#pragma once
#include <Arduino.h>
#include <Wire.h>
namespace fw::bus {
struct I2cDevice {
    int address;
    bool isBound() const { return address != 0; }
};
class I2cVendorLease {
public:
    I2cVendorLease(I2cDevice device, uint32_t ms);
    ~I2cVendorLease();
    explicit operator bool() const { return granted; }
    TwoWire *wire() const;
    uint8_t address() const { return granted ? address_ : 0; }
private:
    bool granted;
    uint8_t address_;
};
}
