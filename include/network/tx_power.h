#pragma once

#include <stdint.h>

namespace fw::network {

// The power for the driver, in quarters of a dBm. It takes 8 to 84 and else keeps
// its own, which is much higher than the lowest, while a saved value may be any int8.
constexpr int8_t txPower(int8_t saved)
{
    return saved < 8 ? 8 : saved > 84 ? 84 : saved;
}

} // namespace fw::network
