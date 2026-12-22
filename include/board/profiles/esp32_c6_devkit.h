#pragma once

// ESP32-C6-DevKitC with a radio and a panel that the user has wired. The env was made from
// the one of the HT-CT62 and still has its name and settings.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "HT-CT62,ESP32-C3 DIY",
    .file = "HTCT62",
    .radio = {{.chip = RF_SX1262, .pins = {8, 10, 6, 7, 5, 4, 3}, .drive = {Pa::Own}}},
    .display = false,
};

} // namespace fw::board
