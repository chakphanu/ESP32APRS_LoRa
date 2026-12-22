#pragma once

// LilyGO T3 V1.6 with an SX1276.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "TTGO LORA32(T3) V1.6,ESP32 DIY",
    .file = "TTGO_LoRa32_V16",
    .radio = {{.chip = RF_SX1276, .pins = {18, 5, 19, 27, 23, 26, 33, 32}, .drive = {Pa::None}}},
    .uart0 = {3, 1},
    .i2c = {21, 22},
    .power = {-1, false},
    .wired = Wired::Radio | Wired::Uart0 | Wired::I2c,
    .header = pinMask(0, 4, 12, 34, 36, 39),
};

} // namespace fw::board
