#pragma once

#include "../driver.h"
#include "../family.h"

namespace fw::sensor::sht {

inline constexpr uint8_t deviceAddress = 0; // Found by probing.
inline constexpr uint64_t quantities = quantitySet({SENSOR_TEMPERATURE, SENSOR_HUMIDITY});
extern const I2cDriver driver;

} // namespace fw::sensor::sht
