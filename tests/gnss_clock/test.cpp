// src/gnss/clock.cpp: the clock is UTC, and so is the receiver, in every time zone.
#include "board/rtc.h"
#include "board/profile.h"
#include "gnss/clock.h"
#include <cassert>
#include <ctime>
#include <initializer_list>
#include <sys/time.h>

static time_t clockNow, library;
static unsigned sets, saves;

extern "C" time_t __wrap_time(time_t *out)
{
    if (out)
        *out = clockNow;
    return clockNow;
}
extern "C" int __wrap_settimeofday(const struct timeval *now, const struct timezone *)
{
    clockNow = now->tv_sec;
    ++sets;
    return 0;
}
#if FW_HAS_PCF85063
bool fw::board::keepTime()
{
    ++saves;
    return true;
}
#endif
void setTime(time_t now) { library = now; }
time_t makeTime(tmElements_t &fields)
{
    struct tm utc{};
    utc.tm_year = fields.Year + 70, utc.tm_mon = fields.Month - 1, utc.tm_mday = fields.Day;
    utc.tm_hour = fields.Hour, utc.tm_min = fields.Minute, utc.tm_sec = fields.Second;
    return timegm(&utc);
}

int main()
{
    tmElements_t utc{};
    utc.Year = 2026 - 1970, utc.Month = 12, utc.Day = 23, utc.Hour = 22, utc.Minute = 30, utc.Second = 10;
    constexpr time_t receiver = 1798065010; // 2026-12-23 22:30:10 UTC
    // A clock that is right stays alone, however often the receiver tells the time.
    for (const int off : {0, 1, -1, 2, -2})
    {
        clockNow = receiver + off;
        library = 0;
        assert(!fw::gnss::syncClock(utc) && !sets && clockNow == receiver + off && library == receiver);
    }
    unsigned count = 0;
    for (const long off : {3L, -3L, 7L * 3600, -7L * 3600, -long(receiver), 1L << 32, (1L << 32) + 1})
    {
        clockNow = receiver + off;
        assert(fw::gnss::syncClock(utc) && clockNow == receiver && sets == ++count);
        assert(!fw::gnss::syncClock(utc) && sets == count);
    }
#if FW_HAS_PCF85063
    assert(saves == sets);
#else
    assert(!saves);
#endif
    // Without a date the parser has the year 2000.
    utc.Year = 30;
    assert(!fw::gnss::syncClock(utc) && sets == count);
}
