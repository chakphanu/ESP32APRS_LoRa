#pragma once

// TTGO LoRa32 V1, with 4 or 8 MB of flash.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "TTGO LORA32 V1,ESP32 DIY",
    .file = "TTGO_LoRa32V1",
    .radio = {{.chip = RF_SX1276, .pins = {18, 5, 19, 27, 14, 26}, .drive = {Pa::None}}},
    .uart0 = {3, 1},
    .i2c = {4, 15},
    .power = {-1, false},
    .wired = Wired::Radio | Wired::Uart0 | Wired::I2c,
    .panel = {.reset = 16},
};

} // namespace fw::board
