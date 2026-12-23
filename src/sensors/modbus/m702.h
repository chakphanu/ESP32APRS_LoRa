#pragma once

#include "../modbus.h"

namespace fw::sensor::m702 {

constexpr ModbusMeasurement measurement(uint16_t type)
{
    switch (type)
    {
    case SENSOR_TVOC: return {0};
    case SENSOR_PM25: return {1};
    case SENSOR_PM100: return {2};
    // Below zero in two's complement. Not checked with a real module.
    case SENSOR_TEMPERATURE: return {3, -1, ModbusScale::DivideTen, true};
    case SENSOR_HUMIDITY: return {4, -1, ModbusScale::DivideTen};
    default: return {-1};
    }
}

inline constexpr uint64_t quantities = measuredBy(measurement);
extern const ModbusDriver driver;

} // namespace fw::sensor::m702
