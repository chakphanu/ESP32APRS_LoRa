#pragma once

#include <cstdint>

namespace fw::board {

// Setup only, after I2C initialization and the factory reset check, before
// binding serial ports and their GPIOs. Includes the actual I2C boot approvals.
uint64_t reservedSerialPins();

} // namespace fw::board
