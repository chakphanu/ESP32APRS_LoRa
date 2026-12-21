#pragma once

#include <cstdint>

namespace fw::board {

// Setup only, after I2C initialization and the factory reset check, before
// binding serial ports and their GPIOs. Includes the actual I2C boot approvals.
uint64_t reservedSerialPins();

// Setup only, after boot I2C approvals and the factory reset check.
// Fixed battery and fan inputs are available unless another owner conflicts.
// The battery gate is reserved here because it must not be an ADC input.
uint64_t reservedAdcPins();

// Setup only. True for a fixed battery gate with no boot-pin conflict.
bool batteryGateAvailable();

} // namespace fw::board
