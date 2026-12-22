#pragma once

// TTGO T1: an ESP32 with an SD slot. The user wires the radio.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "UNKNOWN BOARD",
    .radio = {{.chip = RF_SX1278, .pins = {27, 14, 2, 15, 26, 25}, .drive = {Pa::Own}}},
    .uart0 = {3, 1},
    .uart1 = {32, 33},
    .i2c = {22, 21},
    .power = {-1, false},
};

} // namespace fw::board
