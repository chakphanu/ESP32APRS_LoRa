#pragma once

// The carrier of the buoy, made for the HT-CT62: what it wires on top of a module, and the
// defaults of a new device that go with it. No public schematic. What the role buoy does
// apart from this wiring is in the code that asks fw::feature::buoy.

#undef FW_HAS_BATTERY_ADC
#define FW_HAS_BATTERY_ADC 1

namespace fw::board {

constexpr Profile onBuoyCarrier(Profile board)
{
    board.radio[0].on = true;
    board.radio[0].drive = {Pa::Unknown, 22};
    board.uart1 = {19, 18, true};
    board.gnss = true;
    board.power = {2, true};
    board.wired = 0; // Nobody has told what of this is on its board.
    board.header = 0;
    board.battery = {.pin = 0, .scale = 1 / double{0.0028F}, .oldFactor = 595.24 * 0.0028};
    return board;
}

} // namespace fw::board
