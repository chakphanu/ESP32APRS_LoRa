#pragma once

#include <cstdint>
#include <ctime>
#include <cstdlib>

struct tmElements_t
{
    uint8_t Second, Minute, Hour, Wday, Day, Month, Year;
};

inline time_t makeTime(const tmElements_t &) { std::abort(); }
