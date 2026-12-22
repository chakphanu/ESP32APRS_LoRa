#pragma once
#include <cstddef>
#include <cstdint>

#define IRAM_ATTR
struct SPIClass {};
// The clock moves with each delay(), and by stallMs more in the first one. A pin is
// high from its time on.
inline uint32_t clockMs, stallMs;
inline uint32_t highFrom[8];
inline uint32_t millis() { return clockMs; }
inline void delay(uint32_t ms) { clockMs += ms + stallMs; stallMs = 0; }
inline int digitalRead(uint32_t pin) { return static_cast<int32_t>(clockMs - highFrom[pin]) >= 0; }
constexpr int MSBFIRST = 1, SPI_MODE0 = 0;
struct SPISettings { SPISettings(int, int, int) {} };
