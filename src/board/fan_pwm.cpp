#include "board/fan_pwm.h"

#if defined(T_BEAM_S3_1W)
#include <Arduino.h>
#include <esp32-hal-periman.h>

namespace fw::board {
namespace {

constexpr uint8_t fanPin = 41;
constexpr uint32_t fanFrequency = 1000;
constexpr uint8_t fanResolution = 8;

// Periman clears the extra type on reassignment, including LEDC reattachment
// with a recycled handle address. Leave the Arduino deinit callback intact.
const char fanTag[] = "Fan PWM";

} // namespace

bool fanPwmOwned()
{
    return perimanGetPinBus(fanPin, ESP32_BUS_TYPE_LEDC) &&
           perimanGetPinBusExtraType(fanPin) == fanTag;
}

bool ensureFanPwm()
{
    if (fanPwmOwned())
        return true;
    if (perimanGetPinBusType(fanPin) != ESP32_BUS_TYPE_INIT ||
        !ledcAttach(fanPin, fanFrequency, fanResolution))
        return false;

    void *const binding = perimanGetPinBus(fanPin, ESP32_BUS_TYPE_LEDC);
    if (!binding || perimanGetPinBusExtraType(fanPin))
        return false;
    if (perimanSetPinBusExtraType(fanPin, fanTag) && fanPwmOwned())
        return true;

    // A failed tag installation must not strand our newly attached channel.
    // Only clean up this binding while it is still ours and untagged.
    if (perimanGetPinBus(fanPin, ESP32_BUS_TYPE_LEDC) == binding &&
        !perimanGetPinBusExtraType(fanPin))
        ledcDetach(fanPin);
    return false;
}

bool writeFanPwm(uint8_t dutyPercent)
{
    const uint32_t rawDuty = static_cast<uint32_t>(dutyPercent) *
                             ((1U << fanResolution) - 1U) / 100U;
    return fanPwmOwned() && ledcWrite(fanPin, rawDuty) && fanPwmOwned();
}

} // namespace fw::board
#endif
