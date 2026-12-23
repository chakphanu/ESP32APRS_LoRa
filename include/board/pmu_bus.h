#pragma once

#include "board/profile.h"

#include <cstdint>
#include "bus/i2c_device.h"

struct PowerControl;
namespace fw::radio { class RestClaim; }

namespace fw::board {

// Defined on the boards with a PMU: call these under a condition on the board.
// For the setup of the chip: it claims the bus of the PMU.
fw::bus::I2cStatus approvePmuBus();
fw::bus::I2cDevice pmuDevice();
// Result of boot-time chip preparation, separate from bus and GPIO readiness.
bool pmuOnline();

// PMU preparation succeeded or a GPIO-only boot fallback was selected.
// Runtime bus and rail operations still require a successful lease.
bool powerControlReady();

// Outputs are optional and are preserved if the vendor lease is unavailable.
// XPowers reports the battery's voltage and percentage using its own units
// and sentinel values.
bool readPmuBattery(uint16_t *millivolts, int *percent);

// A failed rail write may leave a subset of rails disabled. On failure the
// control GPIO and power status are unchanged; the caller must retry or
// restore the rails before resuming normal operation.
// The supply of a radio may only go while the radios rest: the claim says so.
bool tryPowerOff(const PowerControl &control, const fw::radio::RestClaim &rest);

} // namespace fw::board
