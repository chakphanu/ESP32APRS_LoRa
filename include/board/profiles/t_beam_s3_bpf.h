#pragma once

// LilyGO T-Beam BPF: a module for 144 to 148 MHz with PA and LNA. The AXP2101 and the panel
// share i2c.

#define FW_HAS_AXP2101 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "LilyGo T-Beam-BPF",
    .file = "TBEAM_S3_BPF",
    .radio = {{.chip = RF_SX1278, .pins = {1, 12, 13, 11, 18, 14, 21, -1, 39}, .vhf = true,
               .drive = {Pa::Fitted, 10, 12}}}, // The maker: 10 dBm, 12 at most. No output is published.
    .uart0 = {44, 43},
    .uart1 = {5, 6, true},
    .gnss = true,
    .i2c = {8, 9},
    .pmu = {0, 4},
    .atPort = 4,
    .radioEnable = 16, // LDO and TCXO
};

} // namespace fw::board
