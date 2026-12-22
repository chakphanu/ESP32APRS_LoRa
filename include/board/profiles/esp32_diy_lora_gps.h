#pragma once

// An ESP32 devkit with a radio, a panel and a GNSS that the user has wired.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "UNKNOWN BOARD",
    .radio = {{.chip = RF_SX1278, .pins = {18, 5, 19, 27, 14, 26, 33}, .drive = {Pa::Own}}},
    .uart0 = {3, 1},
    .uart1 = {.rx = 12, .on = true},
    .gnss = true,
    .i2c = {4, 15},
    .power = {21, false},
    .header = pinMask(0, 1, 2, 3, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39),
};

} // namespace fw::board
