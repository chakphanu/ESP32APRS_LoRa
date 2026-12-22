#pragma once

// LilyGO T-Beam 1W. DIO2 of the SX1262 switches between RX and TX in the module; its Ctrl
// pin only powers the LNA, high in RX.
#include "board/t_beam_1w_pins.h"

#define FW_HAS_FAN 1
#define FW_HAS_BATTERY_ADC 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "LilyGo T-Beam-1W",
    .file = "TBEAM_S3_1W",
    .radio = {{.chip = RF_SX1262,
               .pins = {tbeam1w::radioCs, tbeam1w::radioSck, tbeam1w::radioMiso, tbeam1w::radioMosi,
                        tbeam1w::radioReset, tbeam1w::radioBusy, tbeam1w::radioDio1, -1, tbeam1w::radioLna, false},
               .gain = 19, .maxOutput = 36, .rxGain = 15}},
    .uart0 = {44, 43},
    .uart1 = {5, 6, true},
    .gnss = true,
    .i2c = {8, 9},
    .power = {tbeam1w::radioPower, true},
    .atPort = 4,
};

} // namespace fw::board
