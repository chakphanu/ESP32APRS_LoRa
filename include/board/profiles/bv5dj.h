#pragma once

// The board of BV5DJ. No public schematic, and nobody has told the pins of its radio.

#define FW_HAS_BUTTONS 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "BV5DJ BOARD",
};

} // namespace fw::board
