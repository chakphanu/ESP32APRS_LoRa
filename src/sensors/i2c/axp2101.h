#pragma once

#include "board/pmu_profile.h"
#include "sensor.h"

namespace fw::sensor {

class Reading;

inline bool axp2101BatteryRow(const SensorInfo &row)
{
    return row.enable && row.port == PORT_BATTERY &&
           (row.type == SENSOR_BAT_VOLTAGE || row.type == SENSOR_BAT_PERCENT);
}

#if FW_BOARD_HAS_AXP2101
bool readAxp2101Battery(const Reading &reading);
#endif

} // namespace fw::sensor
