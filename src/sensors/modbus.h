#pragma once

#include "family.h"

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

// A module, or the plain registers. index is the place of the port among those of
// its family.
struct ModbusDriver
{
    ModbusQuery (*query)(unsigned index, uint16_t address);
    ModbusMeasurement (*measurement)(unsigned index, uint16_t type);
};

// The types for which a register map has a register.
constexpr uint64_t measuredBy(ModbusMeasurement (*map)(uint16_t type))
{
    uint64_t set = 0;
    for (uint16_t type = 0; type < SENSOR_NAME_NUM; ++type)
        if (map(type).firstRegister >= 0)
            set |= uint64_t{1} << type;
    return set;
}

namespace registers {
extern const ModbusDriver driver;
}

} // namespace fw::sensor
