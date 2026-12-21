#pragma once

#include "board/adc.h"
#include <array>
#include <utility>

namespace fw::board {

using PulseHandler = void (*)(void *);
namespace fake {
inline PulseHandler handlers[64]{};
inline int failAttach = -1, failRelease = -1;

template<size_t Pin>
void invoke() { handlers[Pin](nullptr); }

template<size_t... Pins>
constexpr auto callbacks(std::index_sequence<Pins...>)
{
    return std::array<void (*)(), sizeof...(Pins)>{invoke<Pins>...};
}
inline constexpr auto trampolines = callbacks(std::make_index_sequence<64>{});
} // namespace fake

inline bool pulseInputReady(uint16_t pin)
{
    return pin < 64 && fake::handlers[pin] && interrupts[pin] == fake::trampolines[pin];
}

inline bool attachPulseInput(uint16_t pin, PulseHandler handler)
{
    if (pin >= 64 || !handler || !availableForDigitalInput(pin) || fake::failAttach == pin)
        return false;
    if (interrupts[pin])
        return pulseInputReady(pin) && fake::handlers[pin] == handler;
    fake::handlers[pin] = handler;
    pinMode(pin, INPUT);
    attachInterrupt(pin, fake::trampolines[pin], RISING);
    return true;
}

inline bool releasePulseInput(uint16_t pin)
{
    if (pin >= 64 || !fake::handlers[pin])
        return true;
    if (!pulseInputReady(pin) || fake::failRelease == pin)
        return false;
    detachInterrupt(pin);
    fake::handlers[pin] = nullptr;
    return true;
}

} // namespace fw::board
