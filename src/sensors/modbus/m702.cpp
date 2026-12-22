#include "../modbus.h"

namespace fw::sensor::m702 {

ModbusQuery query(uint16_t address)
{
    return {address, 6, 5};
}

ModbusMeasurement measurement(uint16_t type)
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

} // namespace fw::sensor::m702
