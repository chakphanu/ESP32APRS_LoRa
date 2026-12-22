#pragma once
#include <string>

// What the AT commands of the radio use.
class String : public std::string
{
public:
    String(const char *text) : std::string(text) {}
    template <typename T> explicit String(T value, unsigned = 0) : std::string(std::to_string(value)) {}
};
inline long constrain(long value, long low, long high) { return value < low ? low : value > high ? high : value; }
