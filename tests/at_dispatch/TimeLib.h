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
    assert(time.Year == 56 && time.Month == 12 && time.Day == 20);
    assert(time.Hour == 12 && time.Minute == 34 && time.Second == 56);
    return 1797770096;
}
