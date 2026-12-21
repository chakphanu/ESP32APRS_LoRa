#pragma once

#include "devices.h"

namespace fw::sensor {

struct ModbusQuery
{
    uint16_t slave;
    uint16_t start;
    uint16_t count;

    bool valid() const
    {
        // FC03 requires a reply, so broadcast is not a read target.
        // Retain byte-sized vendor IDs, including the PZEM general ID.
        return count != 0 && slave != 0 && slave <= UINT8_MAX;
    }
};

inline ModbusQuery modbusQuery(uint8_t port, uint16_t address)
{
    switch (port)
    {
    case PORT_M701: return {address, 2, 7};
    case PORT_M702: return {address, 6, 5};
    case PORT_PZEM: return {address, 0, 9};
    case PORT_MODBUS_16: case PORT_MODBUS_32:
        return {uint16_t(address / 1000), uint16_t(address % 1000),
                uint16_t(port == PORT_MODBUS_16 ? 1 : 2)};
    default: return {};
    }
}

enum class ModbusScale
{
    Unit,
    DivideTen,
    Tenth,
    Thousandth,
    Hundredth
};

struct ModbusMeasurement
{
    // Read the high word first for a two-word measurement.
    int firstRegister;
    int lowRegister = -1;
    ModbusScale scale = ModbusScale::Unit;

    double decode(uint16_t first, uint16_t low) const
    {
        const uint32_t raw = lowRegister >= 0 ? (uint32_t(first) << 16) | low : first;
        const double value = raw;
        switch (scale)
        {
        case ModbusScale::DivideTen: return value / 10.0f;
        case ModbusScale::Tenth: return value * 0.1F;
        case ModbusScale::Thousandth: return value * 0.001F;
        case ModbusScale::Hundredth: return value * 0.01F;
        case ModbusScale::Unit: return value;
        }
        return value;
    }
};

inline ModbusMeasurement modbusMeasurement(uint8_t port, uint16_t type)
{
    switch (port)
    {
    case PORT_M701:
        return {modbusResponseRegister(port, type)};
    case PORT_M702:
    {
        const int index = modbusResponseRegister(port, type);
        return {index, -1, index >= 3 ? ModbusScale::DivideTen : ModbusScale::Unit};
    }
    case PORT_PZEM:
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
    case PORT_MODBUS_16: return {0};
    case PORT_MODBUS_32: return {0, 1};
    default: return {-1};
    }
}

} // namespace fw::sensor
