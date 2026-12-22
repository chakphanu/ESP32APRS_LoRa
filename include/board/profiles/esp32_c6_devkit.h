#pragma once

// ESP32-C6-DevKitC with a radio and a panel that the user has wired. The env was made from
// the one of the HT-CT62 and still has its name and settings.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "HT-CT62,ESP32-C3 DIY",
    .file = "HTCT62",
    .radio = {{.chip = RF_SX1262, .pins = {8, 10, 6, 7, 5, 4, 3}, .drive = {Pa::Own}}},
    .display = false,
    .header = pinMask(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 15, 18, 19, 20, 21, 22, 23),
};

} // namespace fw::board
