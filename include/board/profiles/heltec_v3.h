#pragma once

// Heltec WiFi LoRa 32 V3. No GNSS on it: uart1 is on a header.

#define FW_HAS_BATTERY_ADC 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "HELTEC WiFi LoRa32 V3,ESP32-S3 DIY",
    .file = "HELTEC_LoRa32_V3",
    .radio = {{.chip = RF_SX1262, .pins = {8, 9, 11, 10, 12, 13, 14}, .drive = {Pa::None}}},
    .uart1 = {19, 20, true},
    .i2c = {17, 18},
    .power = {36, false},
    .wired = Wired::Radio | Wired::I2c | Wired::Power, // uart1 is on a header.
    .atPort = 2,
    // 390k and 100k are 204.08. This is 1.5 % more, from the author of the firmware.
    // The row had 204.08 mV for a volt and 0.285 V more. See batteryVolts().
    .battery = {.pin = 1, .gate = 37, .scale = 201.15357F,
                .oldFactor = 204.08 / 201.15357, .oldOffset = -0.285 * (204.08 / 201.15357)},
    .leds = {35},
    .panel = {.reset = 21},
    // Vext in the schematic HTIT-WB32LA(F)_V3.1. The pull-ups of the panel's bus hang on it, too.
    .panelSupply = 36,
    .header = pinMask(2, 3, 4, 5, 6, 7, 19, 20, 26, 33, 34, 38, 39, 40, 41, 42, 45, 46, 47, 48),
};

} // namespace fw::board
