#pragma once

#include "../devices.h"
#include "bus/i2c_device.h"

class Adafruit_Si7021;

namespace fw::sensor {

// One instance per controller, retained for the lifetime of this boot.
class Si7021Driver {
public:
    constexpr Si7021Driver() = default;
    Si7021Driver(const Si7021Driver &) = delete;
    Si7021Driver &operator=(const Si7021Driver &) = delete;

    void invalidate() { generation_ = 0; }
    InitOutcome ensureReady(const bus::I2cVendorLease &lease);
    bool read(const Reading &reading, const bus::I2cVendorLease &lease);

private:
    Adafruit_Si7021 *node_ = nullptr;
    uint32_t generation_ = 0;
};

} // namespace fw::sensor
