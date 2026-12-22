#include "board/battery_voltage.h"

#include "battery_state_internal.h"
#include "board/analog_pins.h"
#include "board/pmu_bus.h"

namespace fw::board {
namespace {

#if FW_BOARD_HAS_AXP2101 || defined(TTGO_T_Beam_S3_SUPREME_V3)
bool readVolts(BatteryUse, float &out)
{
    uint16_t millivolts;
    if (!readPmuBattery(&millivolts, nullptr))
        return false;
    out = static_cast<double>(millivolts) / 1000;
    return true;
}
#else
bool readVolts(BatteryUse use, float &out)
{
    if constexpr (batteryAdcPin < 0)
        return false;
    uint32_t millivolts;
    if (!readBatteryMillivolts(use, millivolts))
        return false;
    out = millivolts / profile.battery.scale;
    return true;
}
#endif

} // namespace

bool measureBattery(BatteryUse use, float &volts)
{
    float measured;
    if (!readVolts(use, measured))
        return false;
    publishBatteryVoltage(measured);
    volts = measured;
    return true;
}

} // namespace fw::board
