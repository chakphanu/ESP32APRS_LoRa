#pragma once

#include <Arduino.h>
#include <cstdint>

// How many ports of a kind the chip has, so how many rows their settings have.
namespace fw::settings {

inline constexpr uint8_t uartCount = SOC_UART_NUM > 2 ? 3 : 2;
inline constexpr uint8_t i2cCount = SOC_I2C_NUM > 1 ? 2 : 1;

} // namespace fw::settings
