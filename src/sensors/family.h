#pragma once

#include "sensor.h"
#include <initializer_list>

namespace fw::sensor {

// What the address of a row means, which also says how its family is reached.
// The kinds on I2C come first, and Modbus has two.
enum class AddressKind : uint8_t {
    I2c,      // of the device, which the row chooses
    Fixed,    // unused: the device has one address
    Probed,   // unused: the driver finds the device
    Channel,  // the input of a converter at one address
    Pin,      // a GPIO
    Unit,     // the Modbus slave of a module
    Register, // Modbus slave * 1000 + register
    Unused
};

constexpr bool onI2c(AddressKind kind) { return kind <= AddressKind::Channel; }

constexpr bool onModbus(AddressKind kind)
{
    return kind == AddressKind::Unit || kind == AddressKind::Register;
}

// One bit for each type of sensor that one acquisition of a device serves.
constexpr uint64_t quantitySet(std::initializer_list<uint16_t> types)
{
    uint64_t set = 0;
    for (const auto type : types)
        set |= uint64_t{1} << type;
    return set;
}

// The identity of a family, which a product without its driver knows too.
struct SensorFamily {
    uint8_t ports[2]; // A family on I2C has its controllers in this order.
    uint8_t portCount;
    AddressKind address;
    uint8_t deviceAddress; // Fixed and Channel
    uint16_t usualAddress; // Of a new row where the row chooses, 0: none or the board's.
    uint64_t quantities;   // I2c, Fixed, Probed and Unit: the rows of one device
};

} // namespace fw::sensor
