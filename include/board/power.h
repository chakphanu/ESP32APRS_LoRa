#pragma once

#include <stdint.h>

#include "board/profile.h"

// Of a board with a PMU, at the start.
#if FW_HAS_AXP152
bool setupPower();
#elif FW_HAS_AXP2101
void setupPower();
#else
inline void setupPower() {}
#endif

void PowerOn();

struct PowerControl
{
    int8_t gpio;
    bool active;
};

// Continue a checked NAWS4 rail restoration from the first unfinished step.
// The caller owns nextRail and resets it before each new restoration. I2C
// operations can wait for the bus, so call without a radio guard.
bool RestoreBoardRails(uint8_t &nextRail);
// Only the power control GPIO and status are changed here.
void PowerOnGPIO(const PowerControl &control);
