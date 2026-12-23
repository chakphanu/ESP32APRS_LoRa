#pragma once

// The board of BV5DJ. No public schematic, and nobody has told the pins of its radio.

#define FW_HAS_PIXELS 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "BV5DJ BOARD",
    .unsetI2c = {21, 22}, // Those of the devkit
    .pixels = {12, 2},
    .sd = {13}, // Nobody has told the pin of the card switch.
    // Buttons: left 27, right 32, up 34, down 35. Pad to keep the power on 25, PPS 26.
    .pullUps = pinMask(27, 32, 34, 35, 25, 26),
    .low = pinMask(13),
    .notAnalog = pinMask(13), // Also in a build without the SD card
    .preset = Preset::NoRadioBus,
};

} // namespace fw::board
