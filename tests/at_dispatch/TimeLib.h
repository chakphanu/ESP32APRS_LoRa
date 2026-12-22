#pragma once

#include <cstdint>
#include <ctime>
#include <cstdlib>

struct tmElements_t
{
    uint8_t Second, Minute, Hour, Wday, Day, Month, Year;
};

inline time_t makeTime(const tmElements_t &time)
{
    struct tm utc{};
    utc.tm_year = time.Year + 70;
    utc.tm_mon = time.Month - 1;
    utc.tm_mday = time.Day;
    utc.tm_hour = time.Hour;
    utc.tm_min = time.Minute;
    utc.tm_sec = time.Second;
    return timegm(&utc);
}
