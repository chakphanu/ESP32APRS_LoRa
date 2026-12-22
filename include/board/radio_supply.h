#pragma once

#include <stdint.h>
#include "board/t_beam_1w_pins.h"

namespace fw::board {

// What a standby can switch off that feeds a radio, from the schematics of LilyGO.
enum class RadioSupply : uint8_t {
    None,       // Nothing, as far as known. Also the Supreme: its ALDO3 goes in deep sleep only.
    ControlPin, // pwr_gpio
    PmuRail     // ALDO2 of the AXP2101
};

constexpr RadioSupply radioSupply([[maybe_unused]] int8_t controlPin)
{
#if defined(T_BEAM_S3_1W)
    return controlPin == tbeam1w::radioPower ? RadioSupply::ControlPin : RadioSupply::None;
#elif defined(TTGO_T_Beam_V1_2)
    return RadioSupply::PmuRail;
#else
    return RadioSupply::None;
#endif
}

} // namespace fw::board
