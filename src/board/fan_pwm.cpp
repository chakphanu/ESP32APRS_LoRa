#include "board/fan_pwm.h"
#include "board/profile.h"

#if FW_HAS_FAN
#include <Arduino.h>
#include <esp32-hal-periman.h>

namespace fw::board {
namespace {

constexpr int8_t fanPwm = profile.fan.pwm;
constexpr uint32_t fanFrequency = 1000;
constexpr uint8_t fanResolution = 8;

// Periman clears the extra type on reassignment, including LEDC reattachment
// with a recycled handle address. Leave the Arduino deinit callback intact.
const char fanTag[] = "Fan PWM";

} // namespace

bool fanPwmOwned()
{
    return perimanGetPinBus(fanPwm, ESP32_BUS_TYPE_LEDC) &&
           perimanGetPinBusExtraType(fanPwm) == fanTag;
}

bool ensureFanPwm()
{
    if (fanPwmOwned())
        return true;
    if (perimanGetPinBusType(fanPwm) != ESP32_BUS_TYPE_INIT ||
        !ledcAttach(fanPwm, fanFrequency, fanResolution))
        return false;

    void *const binding = perimanGetPinBus(fanPwm, ESP32_BUS_TYPE_LEDC);
    if (!binding || perimanGetPinBusExtraType(fanPwm))
        return false;
    if (perimanSetPinBusExtraType(fanPwm, fanTag) && fanPwmOwned())
        return true;

    // A failed tag installation must not strand our newly attached channel.
    // Only clean up this binding while it is still ours and untagged.
    if (perimanGetPinBus(fanPwm, ESP32_BUS_TYPE_LEDC) == binding &&
        !perimanGetPinBusExtraType(fanPwm))
        ledcDetach(fanPwm);
    return false;
}

bool writeFanPwm(uint8_t dutyPercent)
{
    const uint32_t rawDuty = static_cast<uint32_t>(dutyPercent) *
                             ((1U << fanResolution) - 1U) / 100U;
    return fanPwmOwned() && ledcWrite(fanPwm, rawDuty) && fanPwmOwned();
}

} // namespace fw::board
#endif
