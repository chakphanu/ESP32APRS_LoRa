#pragma once

#include "../modbus.h"

namespace fw::sensor::pzem {

constexpr ModbusMeasurement measurement(uint16_t type)
{
    switch (type)
    {
    case SENSOR_VOLTAGE: return {0, -1, ModbusScale::Tenth};
    case SENSOR_CURRENT: return {2, 1, ModbusScale::Thousandth};
    case SENSOR_POWER: return {4, 3, ModbusScale::Tenth};
    case SENSOR_ENERGY: return {6, 5};
    case SENSOR_FREQ: return {7, -1, ModbusScale::Tenth};
    case SENSOR_PF: return {8, -1, ModbusScale::Hundredth};
    default: return {-1};
    }
}

inline constexpr uint64_t quantities = measuredBy(measurement);
extern const ModbusDriver driver;

} // namespace fw::sensor::pzem
