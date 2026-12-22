#pragma once

#include <cmath>
#include <cstring>

// The algorithm of dtostrf in the Arduino ESP32 core for width <= prec + 2.
// It rounds half up, unlike printf, and drops the sign of an infinity.
inline char *dtostrf(double number, signed int, unsigned int prec, char *out)
{
    if (std::isnan(number) || std::isinf(number))
        return std::strcpy(out, std::isnan(number) ? "nan" : "inf");
    char *next = out;
    if (number < 0.0)
    {
        *next++ = '-';
        number = -number;
    }
    double rounding = 2.0;
    for (unsigned i = 0; i < prec; ++i)
        rounding *= 10.0;
    number += 1.0 / rounding;
    double power = 1.0;
    unsigned digits = 1;
    while (number >= 10.0 * power)
    {
        power *= 10.0;
        ++digits;
    }
    number /= power;
    for (digits += prec; digits-- > 0;)
    {
        const int digit = number >= 10 ? 9 : int(number);
        *next++ = char('0' + digit);
        if (digits == prec && prec > 0)
            *next++ = '.';
        number = (number - digit) * 10.0;
    }
    *next = '\0';
    return out;
}
