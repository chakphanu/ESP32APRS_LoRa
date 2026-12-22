#pragma once

// LilyGO T-Beam V1.2 with an SX1278. The AXP2101 is on i2c1. The user wires the panel, and
// switches the GNSS on uart1 on.

#define FW_HAS_AXP2101 1

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "TTGO_T_Beam_V1.2,ESP32 DIY",
    .file = "TTGO_TBeam_V12",
    .radio = {{.chip = RF_SX1278, .pins = {18, 5, 19, 27, 23, 26}, .drive = {Pa::None}}},
    .uart1 = {34, 12, true},
    .i2c = {13, 14},
    .i2c1 = {21, 22},
    .pmu = {.bus = 1, .irq = 35, .prechargeMa = 150, .irqPullUp = true, .ledBlinks = true},
    .wired = Wired::Radio | Wired::Uart1 | Wired::I2c1,
    .atPort = 2,
    .rails = {{PmuOutput::DC5}, // Nothing, but it has always been on. So has DC3.
              {PmuOutput::ALDO3, RailUse::Gnss},
              {PmuOutput::ALDO2, RailUse::Radio},
              {PmuOutput::DC3}},
    .railCount = 4,
    .header = pinMask(2, 13, 14, 15, 25, 36, 39),
};

} // namespace fw::board
