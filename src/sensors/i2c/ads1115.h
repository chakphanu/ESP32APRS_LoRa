#pragma once

#include "../driver.h"

namespace fw::sensor::ads1115 {

// ADDR tied to ground on either controller.
inline constexpr uint8_t deviceAddress = 0x48;
extern const I2cDriver driver;

} // namespace fw::sensor::ads1115
