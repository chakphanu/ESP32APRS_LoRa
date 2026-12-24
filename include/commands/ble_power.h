#pragma once

#include <stdint.h>

namespace fw::ble {

// The transmit power in dBm. All chips with BLE take these, in steps of 3. The highest is
// what the stack starts with.
constexpr int8_t lowestPower = -12, highestPower = 9;

// The power for the stack, while a saved value may be any int8.
constexpr int8_t txPower(int8_t saved)
{
    return saved < lowestPower ? lowestPower : saved > highestPower ? highestPower : saved;
}

} // namespace fw::ble
