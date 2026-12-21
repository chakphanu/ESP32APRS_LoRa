#pragma once

#include <cmath>

namespace fw::wx {

// Retain the legacy float intermediate in Pa for both report formats.
inline float standardMslPressurePa(float stationPressureHpa, float altitude)
{
    const float pressure = stationPressureHpa * 100.0;
    return pressure / std::pow(1 - (altitude / 44330.0), 5.255);
}

} // namespace fw::wx
