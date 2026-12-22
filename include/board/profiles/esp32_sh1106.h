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
};

} // namespace fw::board
