#pragma once

// An ESP32 devkit with a radio and an SH1106 that the user has wired like a TTGO LoRa32 V1.
// It still has the name of that board.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "TTGO LORA32 V1,ESP32 DIY",
    .file = "TTGO_LoRa32V1",
    .radio = {{.chip = RF_SX1276, .pins = {18, 5, 19, 27, 14, 26}, .drive = {Pa::None}}},
    .uart0 = {3, 1},
    .i2c = {4, 15},
    .power = {-1, false},
    .header = pinMask(0, 1, 2, 3, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39),
};

} // namespace fw::board
