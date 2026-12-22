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
    .wired = Wired::Radio | Wired::Uart1 | Wired::Power,
    .atPort = 4,
    // 390k and 100k are 204.08. This is 1.5 % more, from the author of the firmware.
    // The row had 204.08 mV for a volt and 0.285 V more. See batteryVolts().
    .battery = {.pin = 1, .gate = 2, .scale = 201.15357F,
                .oldFactor = 204.08 / 201.15357, .oldOffset = -0.285 * (204.08 / 201.15357)},
    .leds = {18, 18},
    .panel = {38, 39, 40, 41, 42, 21},
    .panelSupply = 3, // Also the GNSS.
    .header = pinMask(4, 5, 6, 7, 17, 26, 37, 43, 44, 45, 46),
};

} // namespace fw::board
