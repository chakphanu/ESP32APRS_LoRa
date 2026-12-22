#pragma once

#include "inputs.h"
#include "bus/i2c_device.h"

namespace fw::sensor {

inline constexpr uint32_t sensorI2cTimeoutMs = 500;
inline constexpr uint8_t aht20Address = 0x38;
inline constexpr uint8_t mcp342xAddress = 0x68;

// ADDR tied to ground on either controller. The configured value is a channel.
inline constexpr uint8_t ads1115Address = 0x48;

enum class I2cDriver : uint8_t {
    Bme, Bmp, Si, Ccs, Ina, Sht, Aht, Mcp, Ads, Count
};

// The persisted address is a device address only for the families of
// configuredI2cAddress().
// ADS and MCP use that field as a channel; SHT selects its address by probe.
struct I2cSensorSource {
    I2cDriver driver = I2cDriver::Count;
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
    switch (row.port) {
    case PORT_BME280_I2C0: case PORT_BME280_I2C1:
        return {I2cDriver::Bme, controller, row.address};
    case PORT_BMP280_I2C0: case PORT_BMP280_I2C1:
        return {I2cDriver::Bmp, controller, row.address};
    case PORT_SI7021_I2C0: case PORT_SI7021_I2C1:
        return {I2cDriver::Si, controller, 0x40};
    case PORT_CCS811_I2C0: case PORT_CCS811_I2C1:
        return {I2cDriver::Ccs, controller, row.address};
    case PORT_INA219_I2C0: case PORT_INA219_I2C1:
        return {I2cDriver::Ina, controller, 0x40};
    case PORT_SHT_I2C0: case PORT_SHT_I2C1:
        return {I2cDriver::Sht, controller, 0};
    case PORT_AHT20_I2C0: case PORT_AHT20_I2C1:
        return {I2cDriver::Aht, controller, aht20Address};
    case PORT_MCP342x_I2C0:
        if (!validExternalAdcChannel(row.address)) return {};
        return {I2cDriver::Mcp, controller, mcp342xAddress};
    case PORT_ADS1115_I2C0: case PORT_ADS1115_I2C1:
        if (!validExternalAdcChannel(row.address)) return {};
        return {I2cDriver::Ads, controller, ads1115Address};
    default:
        return {};
    }
}

inline bool hasI2cRows(const SensorInputs &inputs, I2cDriver driver, int controller)
{
    if (!(controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable))
        return false;
    for (const auto &row : inputs.sensor) {
        if (!row.enable) continue;
        const auto source = i2cSensorSource(row);
        if (source.driver == driver && source.controller == controller)
            return true;
    }
    return false;
}

} // namespace fw::sensor
