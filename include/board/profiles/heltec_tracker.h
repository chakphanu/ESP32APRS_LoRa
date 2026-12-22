#pragma once

// Heltec Wireless Tracker V1.1, not V1.0.

#define FW_HAS_BATTERY_ADC 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "HELTEC HTIT-TRACKER,ESP32-S3 DIY",
    .file = "HTITTracker",
    .radio = {{.chip = RF_SX1262, .pins = {8, 9, 11, 10, 12, 13, 14}, .drive = {Pa::None}}},
    .uart1 = {33, 34, true, 115200},
    .gnss = true,
    .power = {3, true},
    .atPort = 4,
    .battery = {1, 2},
    .leds = {18, 18},
};

} // namespace fw::board
