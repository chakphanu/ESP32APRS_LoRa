#pragma once

#include "../driver.h"
#include "../family.h"

class Adafruit_INA219;

namespace fw::sensor {

// One instance per controller, retained for the lifetime of this boot.
class Ina219Driver {
public:
    constexpr Ina219Driver() = default;
    ~Ina219Driver();
    Ina219Driver(const Ina219Driver &) = delete;
    Ina219Driver &operator=(const Ina219Driver &) = delete;

    void invalidate() { generation_ = 0; }
    InitOutcome ensureReady(const bus::I2cVendorLease &lease);
    bool read(const Reading &reading, const bus::I2cVendorLease &lease);

private:
    Adafruit_INA219 *node_ = nullptr;
    uint32_t generation_ = 0;
};

namespace ina219 {

inline constexpr uint8_t deviceAddress = 0x40;
inline constexpr uint64_t quantities =
    quantitySet({SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER});
extern const I2cDriver driver;

} // namespace ina219
} // namespace fw::sensor
