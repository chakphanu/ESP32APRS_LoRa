#include <Arduino.h>
#include "main.h"
#include "board/power.h"
#include "board/profile.h"
#include "board/power_state.h"
#include "board/pmu_bus.h"
#include "board/pmu_switched.h"
#include "board/display_supply.h"
#include "board/i2c_recovery.h"
#include "radio/rest_claim.h"
#include "sensor.h"

void PowerOnGPIO(const PowerControl &control)
{
    // Power ON
    if (control.gpio >= 0)
    {
        pinMode(control.gpio, control.active ? OUTPUT : OUTPUT_OPEN_DRAIN);
        digitalWrite(control.gpio, control.active ? HIGH : LOW);
    }
    pwr_status = true;
}

void PowerOn()
{
    if (!fw::board::enableSwitchedRails())
        return;

    const PowerControl control{config.pwr_gpio, config.pwr_active};
    PowerOnGPIO(control);
    if (control.gpio >= 0)
        log_d("Power GPIO %d set %s", control.gpio, control.active ? "HIGH" : "LOW");
}

bool RestoreBoardRails(uint8_t &nextRail)
{
    return fw::board::restoreSwitchedRails(nextRail);
}

namespace {

void powerOffFan()
{
    if constexpr (fw::board::hasFan)
        fanStop(); // external cooling fan off while the system sleeps
}

} // namespace

bool fw::board::tryPowerOff(const PowerControl &control, const fw::radio::RestClaim &rest)
{
    log_d("PowerOff");
    if (!rest.mayCut())
        return false;
    powerOffFan();
    if (!cutSwitchedRails())
        return false;

    if (control.gpio >= 0)
    {
        pinMode(control.gpio, control.active ? OUTPUT : OUTPUT_OPEN_DRAIN);
        digitalWrite(control.gpio, control.active ? LOW : HIGH);
        if (displaySupply(control.gpio) == DisplaySupply::ControlPin)
            noteDisplayPowerOff();
    }
    pwr_status = false;
    return true;
}

