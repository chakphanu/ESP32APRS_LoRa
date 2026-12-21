#include "../modbus.h"

namespace fw::sensor::m701 {

ModbusQuery query(uint16_t address)
{
    return {address, 2, 7};
}

ModbusMeasurement measurement(uint16_t type)
{
    switch (type)
    {
    case SENSOR_CO2: return {0};
    case SENSOR_CH2O: return {1};
    case SENSOR_TVOC: return {2};
    case SENSOR_PM25: return {3};
    case SENSOR_PM100: return {4};
    case SENSOR_TEMPERATURE: return {5};
    case SENSOR_HUMIDITY: return {6};
    default: return {-1};
    }
}

} // namespace fw::sensor::m701
