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
// The divider before the ADC. No factor is checked with a voltmeter on a board yet.
[[maybe_unused]] float batteryVolts(double millivolts)
{
#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
    // 390k and 100k are 204.08. This is 1.5 % more, from the author of the firmware.
    return millivolts / 201.15357F;
#elif defined(T_BEAM_S3_1W)
    return millivolts / 333.289F;
#elif defined(BUOY)
    return millivolts * 0.0028F;
#else // APRS_LORA_HT
    return millivolts / 595.24F;
#endif
}

bool readVolts(BatteryUse use, float &out)
{
    if constexpr (batteryAdcPin < 0)
        return false;
    uint32_t millivolts;
    if (!readBatteryMillivolts(use, millivolts))
        return false;
    out = batteryVolts(millivolts);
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
