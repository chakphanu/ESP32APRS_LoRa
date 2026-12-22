#pragma once

#include "sensor.h"

namespace fw::sensor {

// Whether the input gives this type a plain number, which only the equation of the row
// turns into the unit of the type. The other pairs come from a driver that knows the unit,
// or do not exist. Rain is the sum of all pulses of a counter and not one number.
constexpr bool givesRawNumber(uint8_t port, uint16_t type)
{
    switch (port)
    {
    case PORT_ADC: // These two are the curve of an NTC thermistor.
        return type != SENSOR_RAIN && type != SENSOR_TEMPERATURE && type != SENSOR_WATER_TEMPERATURE;
    case PORT_CNT_0:
    case PORT_CNT_1:
        return type != SENSOR_RAIN;
    case PORT_LOGIC:
    case PORT_MODBUS_16:
    case PORT_MODBUS_32:
    case PORT_MCP342x_I2C0:
    case PORT_ADS1115_I2C0:
    case PORT_ADS1115_I2C1:
        return true;
    default:
        return false;
    }
}

} // namespace fw::sensor
