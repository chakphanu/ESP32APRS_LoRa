#pragma once

#include "../driver.h"
#include "../family.h"

namespace fw::sensor::aht20 {

inline constexpr uint8_t deviceAddress = 0x38;
inline constexpr uint64_t quantities = quantitySet({SENSOR_TEMPERATURE, SENSOR_HUMIDITY});
extern const I2cDriver driver;

} // namespace fw::sensor::aht20
