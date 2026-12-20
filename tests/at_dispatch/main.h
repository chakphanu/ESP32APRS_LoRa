#pragma once

#include "Arduino.h"

#define DST_MN 0

using MockTimezone = struct timezone;
inline time_t mockRtc;
inline int mockSetTimeOfDay(const timeval *tv, const MockTimezone *)
{
    assert(!fw::settings::editLocked);
    mockRtc = tv->tv_sec;
    return 0;
}

#define timezone MockTimezone
#define settimeofday mockSetTimeOfDay

struct RestartCalled {};
inline void systemRestart(const char *)
{
    assert(!fw::settings::editLocked);
    throw RestartCalled{};
}
inline bool getLocalTime(struct tm *local, unsigned long timeout)
{
    assert(!fw::settings::editLocked && timeout == 100);
    *local = {};
    local->tm_year = 126;
    local->tm_mon = 11;
    local->tm_mday = 20;
    local->tm_hour = 12;
    local->tm_min = 34;
    local->tm_sec = 56;
    return true;
}
inline String getValue(String text, char separator, int index)
{
    int start = 0;
    for (int i = 0; i < index; ++i)
    {
        start = text.indexOf(separator, start);
        assert(start >= 0);
        ++start;
    }
    int end = text.indexOf(separator, start);
    return end < 0 ? text.substring(start) : text.substring(start, end);
}
