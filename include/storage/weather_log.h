#pragma once

#include <stddef.h>
#include "position/data.h"
#include "sensors/snapshot.h"
#include "weather/binding.h"

namespace fw::storage {

struct WeatherColumns {
    char units[SENSOR_NUMBER][11];
    uint16_t shortAverage; // Bit set if average interval <= sampling interval.
    uint16_t thousandths;  // Bit set for a row with three digits after the point.
    float timeZone;
};

// Synchronous borrow. The report owner keeps every input alive through logWeather.
struct WeatherLog {
    const fw::sensor::SensorSnapshot &sensors;
    const fw::position::PositionData &station;
    const fw::position::PositionData &gnss;
    const fw::wx::Binding *fields;
    size_t fieldCount;
    const WeatherColumns &columns;
    bool gnssBusy = false;
};

} // namespace fw::storage
