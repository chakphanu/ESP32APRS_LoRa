#include "../modbus.h"

namespace fw::sensor::pzem {

ModbusQuery query(uint16_t address)
{
    // The PZEM-004T v3 has its measurements in the input registers. Its holding registers
    // are the alarm threshold and the address.
    // Users report 160 ms at most until the answer, and now and then none at all.
    return {address, 0, 9, ModbusFunction::ReadInput, 500, true};
}

ModbusMeasurement measurement(uint16_t type)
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

} // namespace fw::sensor::pzem
