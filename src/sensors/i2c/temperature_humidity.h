#pragma once

#include "../devices.h"

namespace fw::sensor {

// Publish one complete measurement to the recipients of this request.
inline void publishTemperatureHumidity(const Reading &reading, float temperature, float humidity)
{
    for (int row = 0; row < SENSOR_NUMBER; ++row) {
        if (!reading.accepts(row))
            continue;
        const auto type = reading.inputs.sensor[row].type;
        if (type == SENSOR_TEMPERATURE)
            reading.publish(row, Measured::celsius(temperature));
        else if (type == SENSOR_HUMIDITY)
            reading.publish(row, Measured::relativeHumidity(humidity));
    }
}

} // namespace fw::sensor
