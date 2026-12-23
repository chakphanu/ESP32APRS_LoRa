#pragma once

#include <stdint.h>

namespace fw::sensor {

// False for a port whose family is not in this product, and for a number that this
// firmware does not have. A row there keeps its settings. It takes no bus, pin or
// transaction and has no value, which is not the same as a read that failed.
bool portSupported(uint8_t port);

} // namespace fw::sensor
