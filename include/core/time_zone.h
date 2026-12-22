#pragma once

#include <cmath>

namespace fw {

// The time zone in seconds. Add it to a time only like this: time_t plus a float is a
// float, which is up to a minute wrong because it cannot hold the seconds since 1970.
inline long zoneSeconds(float hours) { return std::lround(hours * 3600); }

} // namespace fw
