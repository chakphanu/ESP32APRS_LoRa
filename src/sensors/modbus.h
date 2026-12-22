#pragma once

#include "devices.h"

namespace fw::sensor {

enum class ModbusFunction : uint8_t
{
    ReadHolding = 0x03,
    ReadInput = 0x04
};

struct ModbusQuery
{
    uint16_t slave;
    uint16_t start;
    uint16_t count;
    // If the module refuses ReadInput, the reader tries ReadHolding.
    ModbusFunction function = ModbusFunction::ReadHolding;
    uint16_t waitMs = 2000; // For the whole answer. ModbusMaster never waits longer.
    bool repeat = false;    // Once, if no answer comes or a damaged one.

    bool valid() const
    {
        // A read requires a reply, so broadcast is not a read target.
        // Retain byte-sized vendor IDs, including the PZEM general ID.
        return count != 0 && slave != 0 && slave <= UINT8_MAX;
    }
};

enum class ModbusScale
{
    Unit,
    DivideTen,
    Tenth,
    Thousandth,
    Hundredth
};

// The generic ports give the register, whatever it measures. A model knows the unit.
struct ModbusMeasurement
{
    // Read the high word first for a two-word measurement.
    int firstRegister;
    int lowRegister = -1;
    ModbusScale scale = ModbusScale::Unit; // To the unit of the type.
    bool twosComplement = false; // Of a single word.

    double decode(uint16_t first, uint16_t low) const
    {
        const uint32_t raw = lowRegister >= 0 ? (uint32_t(first) << 16) | low : first;
        const double value = twosComplement ? double(int16_t(first)) : double(raw);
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

namespace m701 {
ModbusQuery query(uint16_t address);
ModbusMeasurement measurement(uint16_t type);
}

namespace m702 {
ModbusQuery query(uint16_t address);
ModbusMeasurement measurement(uint16_t type);
}

namespace pzem {
ModbusQuery query(uint16_t address);
ModbusMeasurement measurement(uint16_t type);
}

inline ModbusQuery modbusQuery(uint8_t port, uint16_t address)
{
    switch (port)
    {
    case PORT_M701: return m701::query(address);
    case PORT_M702: return m702::query(address);
    case PORT_PZEM: return pzem::query(address);
    case PORT_MODBUS_16: case PORT_MODBUS_32:
        return {uint16_t(address / 1000), uint16_t(address % 1000),
                uint16_t(port == PORT_MODBUS_16 ? 1 : 2)};
    default: return {};
    }
}

inline ModbusMeasurement modbusMeasurement(uint8_t port, uint16_t type)
{
    switch (port)
    {
    case PORT_M701: return m701::measurement(type);
    case PORT_M702: return m702::measurement(type);
    case PORT_PZEM: return pzem::measurement(type);
    case PORT_MODBUS_16: return {0};
    case PORT_MODBUS_32: return {0, 1};
    default: return {-1};
    }
}

} // namespace fw::sensor
