#pragma once

#include "../modbus.h"

namespace fw::sensor::m701 {

constexpr ModbusMeasurement measurement(uint16_t type)
{
    switch (type)
    {
    case SENSOR_CO2: return {0};
    case SENSOR_CH2O: return {1};
    case SENSOR_TVOC: return {2};
    case SENSOR_PM25: return {3};
    case SENSOR_PM100: return {4};
    // Below zero in two's complement. Not checked with a real module.
    case SENSOR_TEMPERATURE: return {5, -1, ModbusScale::Unit, true};
    case SENSOR_HUMIDITY: return {6};
    default: return {-1};
    }
}

inline constexpr uint64_t quantities = measuredBy(measurement);
extern const ModbusDriver driver;

} // namespace fw::sensor::m701
