#pragma once

#include "millis_timer.h"

// Tells when the device restarts because of config.reset_timeout. The time runs from the
// start of the device, or from a change of the setting: with the time since the start, a
// user who turns it on would see a restart at once.
class RegularRestart
{
    MillisTimer timer;
    uint16_t minutes = 0;

public:
    bool due(uint32_t nowMs, uint16_t wantedMinutes)
    {
        if (wantedMinutes != minutes)
        {
            minutes = wantedMinutes;
            timer.restart(nowMs, minutes * 60000u);
        }
        return minutes && timer.due(nowMs);
    }
};
