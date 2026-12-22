#pragma once

#include "board/adc.h"

namespace fw::board {

// Measure the battery in V and keep the value for batterySnapshot(). The factors of the
// boards are only here. A sensor row on an AXP2101 and the system screen ask the PMU
// themselves. False without a reader or a value, and the output stays.
bool measureBattery(BatteryUse use, float &volts);

} // namespace fw::board
