#pragma once

#include <stdint.h>
#include "board/profile.h"

namespace fw::board {

// What a sleep switches off that feeds the panel. After that it has to be set up again.
enum class DisplaySupply : uint8_t {
    None,       // Nothing, as far as known.
    ControlPin, // pwr_gpio
    PmuRail
};

constexpr DisplaySupply displaySupply(int8_t controlPin)
{
    if (profile.hasRailFor(RailUse::Panel))
        return DisplaySupply::PmuRail;
    return controlPin >= 0 && controlPin == profile.panelSupply ? DisplaySupply::ControlPin : DisplaySupply::None;
}

} // namespace fw::board
