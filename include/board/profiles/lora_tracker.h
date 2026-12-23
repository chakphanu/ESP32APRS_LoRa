#pragma once

// APRS LoRa Tracker Rev. 1: a carrier for the HT-CT62. No public schematic.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "APRS LoRa Tracker Rev.1",
    .file = "LoRaTracker",
    .accessPoint = "LoRaTracker",
    .radio = {{.chip = RF_SX1262, .pins = {8, 10, 6, 7, 5, 4, 3}}},
    .uart1 = {.rx = 19, .on = true},
    .gnss = true,
    .i2c = {21, 20, false},
    .power = {2, false},
    .display = false,
    .preset = Preset::LoraTracker,
};

} // namespace fw::board
