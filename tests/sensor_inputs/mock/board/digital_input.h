#pragma once

#include "board/adc.h"
#include <array>
#include <utility>

namespace fw::board {

using PulseHandler = void (*)(void *);
namespace fake {
inline PulseHandler handlers[64]{};
inline int failAttach = -1, failRelease = -1;
inline int rejectLogic = -1, failRead = -1, failLogicRelease = -1;
inline uint64_t logic{0}, low{0};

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
    if (!(fake::logic & (uint64_t{1} << pin))) pinMode(pin, INPUT);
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

inline bool claimLogicInput(uint16_t pin)
{
    if (pin >= 64 || !availableForDigitalInput(pin) || fake::rejectLogic == pin)
        return false;
    const uint64_t bit = uint64_t{1} << pin;
    if (!(fake::logic & bit) && !pulseInputReady(pin))
        pinMode(pin, INPUT);
    fake::logic |= bit;
    events.push_back({"logic.claim", pin, 0, false, millis()});
    return true;
}

inline bool releaseLogicInput(uint16_t pin)
{
    if (pin >= 64 || !(fake::logic & (uint64_t{1} << pin)))
        return true;
    if (fake::failLogicRelease == pin)
        return false;
    fake::logic &= ~(uint64_t{1} << pin);
    events.push_back({"logic.release", pin, 0, false, millis()});
    return true;
}

inline bool readLogicInput(uint16_t pin, bool &high)
{
    if (pin >= 64 || !(fake::logic & (uint64_t{1} << pin)) || fake::failRead == pin)
        return false;
    high = !(fake::low & (uint64_t{1} << pin));
    events.push_back({"logic.read", pin, high, false, millis()});
    ioPoint("logic.read", pin);
    return true;
}

} // namespace fw::board
