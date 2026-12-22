#pragma once

// ESP32-C3 with a panel of 72x40 on the board. The user wires the radio, so it starts off.

namespace fw::board {

inline constexpr Profile ownProfile = {
    .name = "ESP32-C3-Mini,ESP32-C3 DIY",
    .file = "ESP32C3mini",
    .radio = {{.chip = RF_SX1268, .pins = {1, 10, 4, 3, -1, 7}, .on = false, .drive = {Pa::Own}}},
    .uart0 = {20, 21},
    .i2c = {5, 6},
    .power = {8, false},
    .wired = Wired::I2c, // The panel. The radio is wired by hand.
    .header = pinMask(0, 1, 2, 3, 4, 7, 8, 9, 10, 18, 19, 20, 21),
};

} // namespace fw::board
