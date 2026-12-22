#pragma once

// A buoy: another kind of device on one of the other boards. By its pins it was made for
// the HT-CT62.

#define FW_IS_BUOY 1
#undef FW_HAS_BATTERY_ADC
#define FW_HAS_BATTERY_ADC 1

namespace fw::board {

constexpr Profile asBuoy(Profile board)
{
    board.file = ""; // An update from the server would put the firmware without the buoy on it.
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
