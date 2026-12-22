#pragma once

// LilyGO T3 V1.6.1, sold as V2.1, with an SX1278.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "TTGO_T_LORA32_V2.1-GPS,ESP32 DIY",
    .file = "TTGO_LoRa32_V21",
    .radio = {{.chip = RF_SX1278, .pins = {18, 5, 19, 27, 23, 26, 33, 32}, .drive = {Pa::None}}},
    .uart0 = {3, 1},
    .i2c = {21, 22},
    .power = {-1, false},
    .wired = Wired::Radio | Wired::Uart0 | Wired::I2c,
    .leds = {25},
    .header = pinMask(0, 4, 12, 34, 36, 39),
};

} // namespace fw::board
