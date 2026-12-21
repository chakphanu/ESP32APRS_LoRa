#include "board/battery_state.h"
#include "battery_state_internal.h"
#include <freertos/FreeRTOS.h>

// Storage stays in main.cpp to preserve the RTC layout. VbatRead is
// ordinary RAM and indicates that the board has no maintenance reader.
extern float VBat;
extern bool VBat_Flag;
extern float TempNTC;
extern bool VbatRead;

namespace fw::board {
namespace {

portMUX_TYPE batteryMux = portMUX_INITIALIZER_UNLOCKED;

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
    return {VBat, VBat_Flag};
}

void beginBatteryMaintenance(bool supported)
{
    const BatteryGuard guard;
    VbatRead = !supported;
    VBat_Flag = false;
}

void publishMaintenanceVoltage(float voltage)
{
    const BatteryGuard guard;
    VBat = voltage;
    VBat_Flag = true;
}

void publishSensorVoltage(float voltage)
{
    const BatteryGuard guard;
    VBat = voltage;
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
