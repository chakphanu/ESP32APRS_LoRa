#pragma once

// NAWS4: a weather station with two radios on one bus and a modem on uart1. No public
// schematic. The AXP152 is on i2c.

#define FW_HAS_AXP152 1
#define FW_HAS_BATTERY 1 // On a solar charger. No part of the board measures it.
#define FW_HAS_PCF85063 1 // On the bus of the PMU

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "NAWS4,ESP32-S3 DIY",
    .file = "NAWS4",
    .radio = {{.chip = RF_SX1278, .pins = {17, 11, 15, 10, 9, 7}, .offset = 2500, .drive = {Pa::Unknown, 20}},
              {.chip = RF_SX1278, .pins = {16, 11, 15, 10, 46, 6, 5}, .vhf = true, .offset = 1300,
               .drive = {Pa::Unknown, 20}, .maxOutput = 30}},
    .uart0 = {44, 43, true},
    .uart1 = {42, 41, false, 115200},
    .i2c = {13, 14},
    .i2c1 = {21, 47},
    .modem = Modem::Sim7000,
    .pmu = {0},
    .display = false,
    .sd = {18, 48},
    .pmuReset = 3,
    .cpuMhz = 160,
    .preset = Preset::Naws4,
};

} // namespace fw::board
