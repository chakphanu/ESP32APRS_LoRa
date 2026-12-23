#pragma once

#include "core/features.h"

void initEarlyHardware();

// Sets the system time from the clock chip, on a board that has one.
void loadRtcClock();
inline void restoreRtcClock()
{
    if constexpr (fw::feature::pcf85063)
        loadRtcClock();
}

void initBoardPins();

extern unsigned long timeLEDoff, timeLEDon;
