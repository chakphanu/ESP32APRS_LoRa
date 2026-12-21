#pragma once

#include "../devices.h"
#include "bus/i2c_device.h"

class Adafruit_INA219;

namespace fw::sensor {

// One instance per controller, retained for the lifetime of this boot.
class Ina219Driver {
public:
    constexpr Ina219Driver() = default;
    Ina219Driver(const Ina219Driver &) = delete;
    Ina219Driver &operator=(const Ina219Driver &) = delete;

    void invalidate() { generation_ = 0; }
    InitOutcome ensureReady(const bus::I2cVendorLease &lease);
    bool read(const Reading &reading, const bus::I2cVendorLease &lease);

private:
    Adafruit_INA219 *node_ = nullptr;
    uint32_t generation_ = 0;
};

} // namespace fw::sensor
