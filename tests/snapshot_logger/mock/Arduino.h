#pragma once

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>
#include <sys/time.h>
#include <ctime>

#define timezone struct timezone

class String : public std::string {
public:
    using std::string::string;
    String(const std::string &value) : std::string(value) {}
    String(double value, int decimals)
    {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
        assign(buffer);
    }
};

bool getLocalTime(struct tm *out, unsigned wait);
