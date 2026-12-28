#include "board/battery_voltage.h"

#include "battery_state_internal.h"
#include "board/analog_pins.h"
#include "board/pmu_bus.h"
#include "board/profile.h"

namespace fw::board {
namespace {

bool readVolts(BatteryUse use, float &out, int &percent)
{
    if constexpr (pmuMeasuresBattery)
    {
        uint16_t millivolts;
        if (!readPmuBattery(&millivolts, &percent))
            return false;
        out = static_cast<double>(millivolts) / 1000;
    }
    else
    {
        if constexpr (batteryAdcPin < 0)
            return false;
        uint32_t millivolts;
        if (!readBatteryMillivolts(use, millivolts))
            return false;
        out = millivolts / profile.battery.scale;
    }
    return true;
}

} // namespace

bool measureBattery(BatteryUse use, float &volts)
{
    float measured;
    int percent = -1; // Only a gauge tells it. It is never worked out from the voltage.
    if (!readVolts(use, measured, percent))
        return false;
    publishBatteryVoltage(measured, percent);
    volts = measured;
    return true;
}

} // namespace fw::board
