#pragma once

#include <cstdint>

namespace fw::board {

// Read configured RF, shared RF/SD SPI, power and Mode B wake pins.
// Call at setup or while holding a settings Read guard.
uint64_t configuredControlPins();

// By the settings, also of a radio that is switched off: its chip stays wired.
bool radioUsesPin(int pin);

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
