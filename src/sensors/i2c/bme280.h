#pragma once

#include "../driver.h"
#include "../family.h"

namespace fw::sensor::bme280 {

inline constexpr uint64_t quantities =
    quantitySet({SENSOR_TEMPERATURE, SENSOR_HUMIDITY, SENSOR_PRESSURE});
extern const AddressedDriver driver;

} // namespace fw::sensor::bme280
