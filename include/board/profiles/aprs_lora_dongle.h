#pragma once

// APRS LoRa Dongle. No public schematic. Build with -DVHF for the one for 2 m.

#define FW_HAS_PIXELS 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "APRS LoRa Dongle,ESP32-S3 DIY",
    .file = "LoRaDongle",
    #ifdef VHF
    .radio = {{.chip = RF_SX1278, .pins = {11, 18, 8, 10, 12, 13, 14}, .vhf = true, .offset = 1300,
               .drive = {Pa::Unknown, 20}}},
    #else
    .radio = {{.chip = RF_SX1278, .pins = {11, 18, 8, 10, 12, 13, 14}}},
    #endif
    .uart0 = {44, 43, true, 9600},
    .uart1 = {4, 5, true},
    .gnss = true,
    .i2c = {21, 47},
    .power = {17, true},
    .atPort = 4,
    .pixels = {.pin = 45, .announces = true},
    .panel = {38, 39, 40, 41, 42, 16}, // As the Heltec tracker, but for the light
};

} // namespace fw::board
