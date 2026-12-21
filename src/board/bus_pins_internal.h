#pragma once

namespace fw::board::detail {

// Setup only. Check the original I2C pin reservation policy.
bool reservedI2cPair(int controller, int sda, int scl);

} // namespace fw::board::detail
