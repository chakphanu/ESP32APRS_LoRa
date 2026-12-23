#pragma once

#include "inputs.h"
#include "bus/i2c_device.h"

namespace fw::sensor {

inline constexpr uint32_t sensorI2cTimeoutMs = 500;

// The persisted address is a device address only for the families of
// configuredI2cAddress(). A converter uses that field as a channel.
struct I2cSensorSource {
    Family family = Family::none;
    int controller = -1;
    int address = 0;

    fw::bus::I2cDevice device(const SensorInputs &inputs) const
    {
        if (controller == 0)
            return fw::bus::I2cDevice::requested(0, address, inputs.i2c_enable,
                                               inputs.i2c_sda_pin, inputs.i2c_sck_pin);
        if (controller == 1)
            return fw::bus::I2cDevice::requested(1, address, inputs.i2c1_enable,
                                               inputs.i2c1_sda_pin, inputs.i2c1_sck_pin);
        return {};
    }
};

// External ADCs store their channel in the full 16-bit address field.
inline constexpr bool validExternalAdcChannel(uint16_t channel)
{
    return channel < 4;
}

inline I2cSensorSource i2cSensorSource(const SensorInfo &row)
{
    const int controller = sensorI2cController(row.port);
    if (controller < 0)
        return {};
    const Family family = familyOfPort(row.port);
    const SensorFamily &identity = families[unsigned(family)];
    if (identity.address == AddressKind::I2c)
        return {family, controller, row.address};
    if (identity.address == AddressKind::Channel && !validExternalAdcChannel(row.address))
        return {};
    return {family, controller, identity.deviceAddress};
}

inline bool hasI2cRows(const SensorInputs &inputs, Family family, int controller)
{
    if (!(controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable))
        return false;
    for (const auto &row : inputs.sensor) {
        if (!row.enable) continue;
        const auto source = i2cSensorSource(row);
        if (source.family == family && source.controller == controller)
            return true;
    }
    return false;
}

} // namespace fw::sensor
