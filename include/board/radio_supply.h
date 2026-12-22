#pragma once

#include <stdint.h>
#include "board/t_beam_1w_pins.h"

namespace fw::board {

// What a standby can switch off that feeds a radio, from the schematics of LilyGO.
enum class RadioSupply : uint8_t {
    None,       // Nothing, as far as known. The radio of the T-Beam BPF hangs on GPIO16,
                // which goes high at the start of taskAPRS and which no sleep but Mode C lets go.
    ControlPin, // pwr_gpio
    PmuRail     // See pmu_rails.cpp
};

constexpr RadioSupply radioSupply([[maybe_unused]] int8_t controlPin)
{
#if defined(T_BEAM_S3_1W)
    return controlPin == tbeam1w::radioPower ? RadioSupply::ControlPin : RadioSupply::None;
#elif defined(TTGO_T_Beam_V1_2) || defined(T_BEAM_S3_SUPREME)
    return RadioSupply::PmuRail;
#else
    return RadioSupply::None;
#endif
}

} // namespace fw::board
