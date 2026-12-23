#pragma once

#include "../driver.h"

namespace fw::sensor::mcp342x {

inline constexpr uint8_t deviceAddress = 0x68;
extern const I2cDriver driver;

} // namespace fw::sensor::mcp342x
