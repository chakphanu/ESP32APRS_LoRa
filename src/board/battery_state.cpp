#include "board/battery_state.h"
#include "battery_state_internal.h"
#include <freertos/FreeRTOS.h>

// Storage is in retained.cpp.
extern float VBat;
extern bool VBat_Flag;
extern float TempNTC;

namespace fw::board {
namespace {

portMUX_TYPE batteryMux = portMUX_INITIALIZER_UNLOCKED;
int8_t gaugePercent = -1; // Of the newest published voltage

class BatteryGuard
{
public:
    BatteryGuard() { portENTER_CRITICAL(&batteryMux); }
    ~BatteryGuard() { portEXIT_CRITICAL(&batteryMux); }
    BatteryGuard(const BatteryGuard &) = delete;
    BatteryGuard &operator=(const BatteryGuard &) = delete;
};

} // namespace

BatterySnapshot batterySnapshot()
{
    const BatteryGuard guard;
    return {VBat, VBat_Flag, gaugePercent};
}

void beginBatteryMaintenance()
{
    const BatteryGuard guard;
    VBat_Flag = false;
}

void publishBatteryVoltage(float voltage, int percent)
{
    const BatteryGuard guard;
    VBat = voltage;
    gaugePercent = percent >= 0 && percent <= 100 ? percent : -1;
    VBat_Flag = true;
}

float ntcTemperature()
{
    const BatteryGuard guard;
    return TempNTC;
}

void publishNtcTemperature(float celsius)
{
    const BatteryGuard guard;
    TempNTC = celsius;
}

} // namespace fw::board
