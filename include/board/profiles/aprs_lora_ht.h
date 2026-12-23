#pragma once

// APRS LoRa HT. No public schematic.

#define FW_HAS_IP5306 1
#define FW_HAS_ENCODER 1
#define FW_HAS_BATTERY_ADC 1
#define FW_HAS_PIXELS 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "APRS LoRa HT,ESP32-S3 DIY",
    .file = "LoRaHT",
    .accessPoint = "LoRa_HT",
    .radio = {{.chip = RF_SX1268, .pins = {17, 18, 8, 10, 11, 14, 45},
               // Nobody has told of a PA: only this gain, which the firmware has always set.
               .drive = {Pa::Unknown, 10}, .gain = 15, .maxOutput = 30, .rxGain = 5}},
    .uart1 = {44, 43, true},
    .gnss = true,
    .i2c = {21, 47},
    .power = {41, true},
    .atPort = 4,
    .battery = {3, -1, 595.24F, true},
    .pixels = {.pin = 42, .announces = true},
    .encoder = {1, 2, 0},
    // The encoder, and pins of which nobody has told what is on them.
    .inputs = pinMask(0, 1, 2, 38, 40, 48, 45, 12),
    .low = pinMask(13, 39),
};

} // namespace fw::board
