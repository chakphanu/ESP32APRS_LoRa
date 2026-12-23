/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "fan_fsm.h"
#include "board/profile.h"

#if FW_HAS_FAN
#include "board/fan_pwm.h"
#include "ntc.h"
#include "board/battery_state.h"
#include "board/adc.h"
#include "board/analog_pins.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>

/*
 * Cooling fan control (T-Beam-1W only).
 *
 * Schematic: GPIO41 -> gate of Q1 (AO3400 N-MOSFET, 10k pull-down) switching
 * the fan return; the NTC (NCP18XH103F03RB, 10k, B25/50 = 3380 K) sits between
 * 3V3 and GPIO14 with a 10k pull-down, so the ADC voltage rises with the
 * temperature.
 */
namespace {

using fw::sensor::FanAction;
using fw::sensor::planFanOutput;

portMUX_TYPE fanMux = portMUX_INITIALIZER_UNLOCKED;
fw::sensor::FanCore controller;

class FanGuard
{
public:
    FanGuard() { portENTER_CRITICAL(&fanMux); }
    ~FanGuard() { portEXIT_CRITICAL(&fanMux); }
    FanGuard(const FanGuard &) = delete;
    FanGuard &operator=(const FanGuard &) = delete;
};

void bindingLost()
{
    const uint32_t now = millis();
    const FanGuard guard;
    controller.bindingLost(now);
}

} // namespace

fw::sensor::FanSnapshot fw::sensor::fanSnapshot()
{
    const FanGuard guard;
    return controller.snapshot();
}

float getFanTemperature()
{
    return fw::sensor::fanSnapshot().temperature;
}

uint8_t getFanDuty()
{
    return fw::sensor::fanSnapshot().duty;
}

// The loop calls this only after the worker has relinquished control.
void fanStop()
{
    const uint32_t now = millis();
    {
        const FanGuard guard;
        if (!controller.beginStop(now))
            return;
    }

    const bool success = fw::board::writeFanPwm(0);
    const uint32_t finished = millis();
    const FanGuard guard;
    controller.finishStop(success, finished);
}

void fanTask()
{
    // Detect a lost binding even between reads.
    // The worker is the only active owner. The loop must acquire a park
    // acknowledgement before writing, and Web only reads the output record.
    if (controller.output().known() && !fw::board::fanPwmOwned())
        bindingLost();

    const uint32_t now = millis();
    if (!controller.sampleDue(now))
        return;
    {
        const FanGuard guard;
        if (!controller.beginSample(now))
            return;
    }

    uint32_t mv;
    if (!fw::board::readAdcMillivolts(fw::board::fanAdcPin, mv) ||
        mv < 50 || mv > 3250)
    {
        const uint32_t failedAt = millis();
        const FanGuard guard;
        controller.invalidSample(failedAt);
        return;
    }

    const float temperature = static_cast<float>(getTempNTC(mv));
    fw::board::publishNtcTemperature(temperature);

    if (!fw::board::fanPwmOwned())
        bindingLost();
    if (!fw::board::ensureFanPwm())
    {
        const uint32_t failedAt = millis();
        const FanGuard guard;
        controller.unavailableSample(temperature, failedAt);
        return;
    }

    const auto command = planFanOutput(temperature, controller.output());
    const uint32_t preparedAt = millis();
    {
        const FanGuard guard;
        if (!controller.beginOutput(command, preparedAt))
            return;
    }
    if (command.action == FanAction::Kick)
    {
        const bool kicked = fw::board::writeFanPwm(100);
        const uint32_t kickedAt = millis();
        {
            const FanGuard guard;
            if (!controller.finishKick(kicked, kickedAt) || !kicked)
                return;
        }
        delay(500);
    }

    const bool changed = command.action != FanAction::Keep;
    const bool applied = !changed || fw::board::writeFanPwm(command.duty);
    if (applied && changed && command.duty > 0)
        log_d("Fan: %.1fC -> %u%%", temperature, (unsigned)command.duty);

    const bool owned = applied && fw::board::fanPwmOwned();
    const uint32_t finishedAt = millis();
    const FanGuard guard;
    controller.finishSample(applied, owned, finishedAt);
}

void fw::sensor::fanInit()
{
    const uint32_t now = millis();
    {
        const FanGuard guard;
        if (!controller.beginInit(now))
            return;
    }

    const bool success = fw::board::ensureFanPwm() && fw::board::writeFanPwm(0);
    const uint32_t finished = millis();
    const FanGuard guard;
    controller.finishInit(success, finished);
}
#endif
