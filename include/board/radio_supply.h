#pragma once

#include <stdint.h>
#include "board/profile.h"

namespace fw::board {

// What a standby can switch off that feeds a radio, from the schematics of LilyGO.
enum class RadioSupply : uint8_t {
    None,       // Nothing, as far as known. The radio of the T-Beam BPF hangs on GPIO16,
                // which goes high at the start of taskAPRS and which no sleep but Mode C lets go.
    ControlPin, // pwr_gpio
    PmuRail
};

constexpr RadioSupply radioSupply(int8_t controlPin)
{
    if (profile.hasRailFor(RailUse::Radio))
        return RadioSupply::PmuRail;
    return controlPin >= 0 && controlPin == profile.radioSupply ? RadioSupply::ControlPin : RadioSupply::None;
}

} // namespace fw::board
