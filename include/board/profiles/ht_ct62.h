#pragma once

// Heltec HT-CT62: ESP32-C3 and SX1262 in one module, the rest is up to the carrier.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "HT-CT62,ESP32-C3 DIY",
    .file = "HTCT62",
    .radio = {{.chip = RF_SX1262, .pins = {8, 10, 6, 7, 5, 4, 3}, .drive = {Pa::None}}},
    .display = false,
    .wired = Wired::Radio, // Inside the module
    .header = pinMask(0, 1, 2, 9, 18, 19, 20, 21),
};

} // namespace fw::board
