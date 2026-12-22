#pragma once

#include <cmath>
#include <limits>
#include <stdint.h>

namespace fw::wx::detail {

// The projection keeps what is not finite, and the formatters decide about it.
inline float toFloat(double value)
{
    constexpr float maximum = std::numeric_limits<float>::max();
    if (value > maximum)
        return std::numeric_limits<float>::infinity();
    if (value < -maximum)
        return -std::numeric_limits<float>::infinity();
    return static_cast<float>(value);
}

// For a report that sends whole numbers. False for a value below zero, for one that is
// too large and for one that is not a number.
inline bool roundWhole(float value, uint32_t &out)
{
    const float whole = std::round(value);
    if (!(whole >= 0.0F && whole < 4294967296.0F))
        return false;
    out = static_cast<uint32_t>(whole);
    return true;
}

} // namespace fw::wx::detail
