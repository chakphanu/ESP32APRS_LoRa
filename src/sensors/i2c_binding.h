#pragma once

#include "inputs.h"
#include "bus/i2c_device.h"

namespace fw::sensor {

inline constexpr uint32_t sensorI2cTimeoutMs = 500;
inline constexpr uint8_t aht20Address = 0x38;
inline constexpr uint8_t ads1115Address(int controller)
{
    return controller == 0 ? 0x48 : 0x72;
}

enum class I2cDriver : uint8_t {
    Bme, Bmp, Si, Ccs, Ina, Sht, Aht, Mcp, Ads, Count
};

// The persisted address is a device address only for these three families.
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

inline I2cSensorSource i2cSensorSource(const SensorInfo &row)
{
    const int controller = usesSensorBus1(row.port) ? 1 : 0;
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
        return {I2cDriver::Mcp, 0, 0x68};
    case PORT_ADS1115_I2C0: case PORT_ADS1115_I2C1:
        return {I2cDriver::Ads, controller, ads1115Address(controller)};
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

// Legacy single-slot drivers keep the first physical source they bind.
struct I2cSensorBinding {
    int8_t controller = -1;
    uint8_t address = 0;
    bool ready = false;

    bool occupied() const { return controller >= 0; }
    bool matches(const I2cSensorSource &source) const
    {
        return controller == source.controller && address == source.address;
    }

    void bind(const I2cSensorSource &source)
    {
        controller = static_cast<int8_t>(source.controller);
        address = static_cast<uint8_t>(source.address);
        ready = false;
    }
};

} // namespace fw::sensor
