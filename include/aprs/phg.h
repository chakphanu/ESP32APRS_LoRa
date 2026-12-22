#pragma once

#include <stdint.h>

namespace fw::aprs {

// APRS101 chapter 7. A value whose character is not in the table is -1.
struct Phg
{
    int32_t powerWatts;
    int32_t heightFeet;
    int32_t gainDb;
    int32_t directivityDegrees; // 0 = omni, 360 = north

    int32_t heightMeters() const { return heightFeet < 0 ? -1 : int32_t(heightFeet * 0.3048); }
};

// Reads the four characters after "PHG". Any byte values are allowed.
Phg decodePhg(const char *digits);

} // namespace fw::aprs
