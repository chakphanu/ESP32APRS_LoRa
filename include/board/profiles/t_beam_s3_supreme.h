#pragma once

// LilyGO T-Beam Supreme with an SX1262. The AXP2101 is on i2c1.

#define FW_HAS_AXP2101 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "T_BEAM_S3_SUPREME",
    .file = "TBEAM_S3_SUPREME",
    .radio = {{.chip = RF_SX1262, .pins = {10, 12, 13, 11, 5, 4, 1}, .drive = {Pa::None}}},
    .uart0 = {3, 1},
    .uart1 = {9, 8, true},
    .gnss = true,
    .i2c = {17, 18},
    .i2c1 = {42, 41},
    .pmu = {1, 40},
    .atPort = 4,
    .bmeAddress = 0x77,
};

} // namespace fw::board
