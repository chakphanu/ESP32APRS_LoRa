#pragma once

#include "board/profile.h"
#include "sensor.h"

namespace fw::sensor {

class Reading;

inline bool axp2101BatteryRow(const SensorInfo &row)
{
    return row.enable && row.port == PORT_BATTERY &&
           (row.type == SENSOR_BAT_VOLTAGE || row.type == SENSOR_BAT_PERCENT);
}

bool readAxp2101Battery(const Reading &reading);

} // namespace fw::sensor
