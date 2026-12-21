/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#if defined(T_BEAM_S3_1W)
#include "sensors/fan.h"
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

constexpr float fanTempStart = 40.0F;
constexpr float fanTempStop = 35.0F;
constexpr float fanTempFull = 60.0F;
constexpr uint8_t fanDutyIdle = 25;
constexpr uint32_t fanPeriodMs = 1000;

portMUX_TYPE fanMux = portMUX_INITIALIZER_UNLOCKED;
fw::sensor::FanSnapshot snapshot{};
// These fields belong to the worker, or the loop after park acknowledgement.
bool pwmKnown = false;
bool sampled = false;
uint32_t lastRead = 0;

class FanGuard
{
public:
    FanGuard() { portENTER_CRITICAL(&fanMux); }
    ~FanGuard() { portEXIT_CRITICAL(&fanMux); }
    FanGuard(const FanGuard &) = delete;
    FanGuard &operator=(const FanGuard &) = delete;
};

void publish(const fw::sensor::FanSnapshot &value)
{
    const FanGuard guard;
    snapshot = value;
}

uint8_t requestedDuty(float temperature, bool running)
{
    if (temperature >= fanTempFull)
        return 100;
    if (temperature >= fanTempStart)
    {
        const float ratio = (temperature - fanTempStart) / (fanTempFull - fanTempStart);
        return static_cast<uint8_t>(fanDutyIdle + ratio * (100 - fanDutyIdle));
    }
    if (running && temperature > fanTempStop)
        return fanDutyIdle;
    return 0;
}

bool applyDuty(fw::sensor::FanSnapshot &value, uint8_t pct)
{
    pwmKnown = fw::board::writeFanPwm(pct);
    if (pwmKnown)
        value.duty = pct;
    return pwmKnown;
}

} // namespace

fw::sensor::FanSnapshot fw::sensor::fanSnapshot()
{
    const FanGuard guard;
    return snapshot;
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
    auto state = fw::sensor::fanSnapshot();
    state.ready = false;
    publish(state);
    applyDuty(state, 0);
    publish(state);
}

void fanTask()
{
    // A lost binding invalidates the previous PWM command even between reads.
    if (pwmKnown && !fw::board::fanPwmOwned())
    {
        pwmKnown = false;
        auto state = fw::sensor::fanSnapshot();
        state.ready = false;
        publish(state);
    }

    const uint32_t now = millis();
    if (sampled && uint32_t(now - lastRead) < fanPeriodMs)
        return;
    sampled = true;
    lastRead = now;

    auto state = fw::sensor::fanSnapshot();
    uint32_t mv;
    if (!fw::board::readAdcMillivolts(fw::board::fanAdcPin, mv) ||
        mv < 50 || mv > 3250)
    {
        // Preserve the last valid temperature and the last applied duty.
        state.ready = false;
        publish(state);
        return;
    }

    state.temperature = static_cast<float>(getTempNTC(mv));
    fw::board::publishNtcTemperature(state.temperature);
    state.ready = false;

    if (!fw::board::fanPwmOwned())
        pwmKnown = false;
    if (!fw::board::ensureFanPwm())
    {
        publish(state);
        return;
    }

    const bool running = pwmKnown && state.duty > fanDutyIdle;
    const uint8_t requested = requestedDuty(state.temperature, running);
    if (!pwmKnown || requested != state.duty)
    {
        // Preserve the existing output policy: a request of 25% or less
        // stops the fan, even in the hysteresis range.
        if (requested > fanDutyIdle && requested < 50 && !running)
        {
            if (!applyDuty(state, 100))
            {
                publish(state);
                return;
            }
            publish(state);
            delay(500);
        }

        const uint8_t duty = requested <= fanDutyIdle ? 0 : requested;
        if (!applyDuty(state, duty))
        {
            publish(state);
            return;
        }
        if (duty > 0)
            log_d("Fan: %.1fC -> %u%%", state.temperature, (unsigned)duty);
    }

    pwmKnown = pwmKnown && fw::board::fanPwmOwned();
    state.ready = pwmKnown;
    publish(state);
}

void fw::sensor::fanInit()
{
    auto state = fanSnapshot();
    state.ready = false;
    publish(state);
    pwmKnown = false;
    if (fw::board::ensureFanPwm())
        applyDuty(state, 0);
    publish(state);
    sampled = false;
}
#endif
