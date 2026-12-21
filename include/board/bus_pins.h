#pragma once

#include <cstdint>

namespace fw::board {

// Read only the configured RF controls, shared RF/SD SPI and power pins.
// Call at setup or while holding a settings Read guard.
uint64_t configuredControlPins();

// Setup only, at the start of initPrimaryI2c(). Preserve exclusions for
// power, the boot display and SD SPI across a later factory reset.
void captureBootAdcExclusions();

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
