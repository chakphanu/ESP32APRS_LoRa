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
    .pmu = {.bus = 1, .irq = 40, .offBelow = 2800, .irqLevel = 2},
    .wired = Wired::Radio | Wired::Uart1 | Wired::I2c | Wired::I2c1,
    .atPort = 4,
    .rails = {{PmuOutput::DC5},                   // M.2 socket
              {PmuOutput::ALDO1, RailUse::Panel}, // and BME280, magnetometer
              {PmuOutput::ALDO3, RailUse::Radio},
              {PmuOutput::BLDO2}, // Pin header
              {PmuOutput::ALDO2}, // Sensors
              {PmuOutput::ALDO4, RailUse::Gnss},
              {PmuOutput::BLDO1}, // SD card
              {PmuOutput::DC3}},  // M.2 socket
    .railCount = 8,
    .bmeAddress = 0x77,
    .header = pinMask(2, 3, 21, 38, 39, 43, 44, 45, 46, 48),
};

} // namespace fw::board
