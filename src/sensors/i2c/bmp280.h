#pragma once

#include "../driver.h"
#include "../family.h"

namespace fw::sensor::bmp280 {

inline constexpr uint64_t quantities = quantitySet({SENSOR_TEMPERATURE, SENSOR_PRESSURE});
extern const AddressedDriver driver;

} // namespace fw::sensor::bmp280
