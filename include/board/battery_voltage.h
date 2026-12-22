#pragma once

#include "board/adc.h"

namespace fw::board {

// Measure the battery in V and keep the value for batterySnapshot(). The only way from
// the ADC or the PMU to a voltage, for the service, the sensor row and all that read the
// snapshot. False without a reader or a value, and the output stays.
bool measureBattery(BatteryUse use, float &volts);

} // namespace fw::board
