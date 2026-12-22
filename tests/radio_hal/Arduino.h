#pragma once
#include <cassert>
#include <cstddef>
#include <cstdint>

#define IRAM_ATTR
struct SPIClass {};
// The clock moves with each delay(). A pin is high from its time on. The task is
// paused for stallMs right after it has read a pin.
inline uint32_t clockMs, stallMs;
inline uint32_t highFrom[8];
inline uint32_t millis()
{
    static uint32_t reads = 0;
    assert(++reads < 1000000 && "endless wait");
    return clockMs;
}
inline void delayMicroseconds(uint32_t) {}
inline void yield() {}
inline void delay(uint32_t ms) { clockMs += ms; }
inline int digitalRead(uint32_t pin)
{
    const bool high = static_cast<int32_t>(clockMs - highFrom[pin]) >= 0;
    clockMs += stallMs;
    stallMs = 0;
    return high;
}
constexpr int MSBFIRST = 1, SPI_MODE0 = 0;
struct SPISettings { SPISettings(int, int, int) {} };
