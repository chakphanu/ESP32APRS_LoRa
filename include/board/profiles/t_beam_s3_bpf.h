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
    .pmu = {.bus = 0, .irq = 4, .offBelow = 3000, .irqLevel = 2, .setsDc1 = true},
    .wired = Wired::Radio | Wired::Uart1 | Wired::I2c,
    .atPort = 4,
    .radioEnable = 16, // LDO and TCXO
    // BLDO1 feeds nothing. The other rails of the pin header have always gone off in every sleep.
    .rails = {{PmuOutput::DC5},
              {PmuOutput::ALDO1},
              {PmuOutput::ALDO3, RailUse::Header},
              {PmuOutput::BLDO2},
              {PmuOutput::ALDO2}, // SD card
              {PmuOutput::ALDO4, RailUse::Gnss},
              {PmuOutput::DC3}},
    .railCount = 7,
    .header = pinMask(2, 15, 17, 38, 40, 41, 42, 43, 44, 45, 46, 47, 48),
};

} // namespace fw::board
