#pragma once

#include <stdint.h>
#include <limits>

namespace fw::wx::detail {

inline bool assign(float &out, double value)
{
    // Preserve non-finite values for the report's field-specific formatting.
    constexpr float maximum = std::numeric_limits<float>::max();
    if (value > maximum)
        out = std::numeric_limits<float>::infinity();
    else if (value < -maximum)
        out = -std::numeric_limits<float>::infinity();
    else
        out = static_cast<float>(value);
    return true;
}

template <typename UInt>
inline bool assign(UInt &out, double value)
{
    static_assert(std::numeric_limits<UInt>::is_integer &&
                  !std::numeric_limits<UInt>::is_signed &&
                  std::numeric_limits<UInt>::digits <= 32);
    // Floating-to-integer conversion truncates before checking the range.
    constexpr double limit = double(std::numeric_limits<UInt>::max()) + 1.0;
    if (!(value > -1.0 && value < limit))
        return false;
    out = static_cast<UInt>(value);
    return true;
}

inline bool assign(uint8_t &out, double value)
{
    // The old UV projection used a uint16_t store. Retain its low byte
    // without accessing the adjacent byte of WeatherData.
    uint16_t wide;
    if (!assign(wide, value))
        return false;
    out = static_cast<uint8_t>(wide);
    return true;
}

} // namespace fw::wx::detail
