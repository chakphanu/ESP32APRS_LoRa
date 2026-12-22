#pragma once

#include "sensor.h"
#include "config/serial_settings.h"
#include <cstring>

// Values owned by the sensor worker. Never refer to the live Configuration
// after releasing its Read guard.
struct SensorInputs
{
    SensorInfo sensor[SENSOR_NUMBER];
    uint64_t controlPins;
    uint32_t i2c_freq, i2c1_freq;
    int8_t i2c_sda_pin, i2c_sck_pin, i2c1_sda_pin, i2c1_sck_pin;
    bool i2c_enable, i2c1_enable;
    fw::settings::SerialSettings serial;
    int8_t modbus_de_gpio;
    uint8_t modbus_address;
    bool gnss_enable, onewire_enable;
};

inline int firstEnabledSensor(const SensorInputs &inputs, uint8_t port)
{
    for (int row = 0; row < SENSOR_NUMBER; ++row)
        if (inputs.sensor[row].enable && inputs.sensor[row].port == port)
            return row;
    return -1;
}

inline uint64_t digitalControlPins(const SensorInputs &inputs)
{
    uint64_t pins = inputs.controlPins;
    if (inputs.serial.modbusChannel > 0 && inputs.modbus_de_gpio >= 0 &&
        inputs.modbus_de_gpio < 64)
        pins |= uint64_t{1} << inputs.modbus_de_gpio;
    return pins;
}

inline bool sameModbusTransport(const fw::settings::SerialSettings &a,
                                const fw::settings::SerialSettings &b)
{
    if (a.modbusChannel != b.modbusChannel)
        return false;
    // Modbus channels are one-based physical UART numbers. Only changes
    // to the requested controller affect the sampled row's identity.
    const int controller = a.modbusChannel - 1;
    if (controller < 0 || controller >= 3)
        return true;
    const auto &oldUart = a.uart[controller];
    const auto &newUart = b.uart[controller];
    return oldUart.enabled == newUart.enabled && oldUart.baud == newUart.baud &&
           oldUart.rx == newUart.rx && oldUart.tx == newUart.tx;
}

struct SensorRowChanges
{
    uint16_t identity;
    uint16_t preserveRain;
};

inline bool sameSensorSource(const SensorInfo &a, const SensorInfo &b)
{
    return a.enable == b.enable && a.port == b.port && a.type == b.type &&
           a.address == b.address && std::strncmp(a.unit, b.unit, sizeof(a.unit)) == 0;
}

inline bool sameSensorIdentity(const SensorInfo &a, const SensorInfo &b)
{
    return sameSensorSource(a, b) && std::memcmp(a.eqns, b.eqns, sizeof(a.eqns)) == 0;
}

inline bool sameSensorTimingAndName(const SensorInfo &a, const SensorInfo &b)
{
    return a.samplerate == b.samplerate && a.averagerate == b.averagerate &&
           std::strncmp(a.parm, b.parm, sizeof(a.parm)) == 0;
}

// Classify configured sensor ports independently of controller availability.
// The bus owner decides whether this target can service the request.
inline constexpr int sensorI2cController(uint8_t port)
{
    switch (port)
    {
    case PORT_BME280_I2C0: case PORT_BMP280_I2C0: case PORT_SI7021_I2C0:
    case PORT_CCS811_I2C0: case PORT_SHT_I2C0: case PORT_INA219_I2C0:
    case PORT_MCP342x_I2C0: case PORT_ADS1115_I2C0: case PORT_AHT20_I2C0:
        return 0;
    case PORT_BME280_I2C1: case PORT_BMP280_I2C1: case PORT_SI7021_I2C1:
    case PORT_CCS811_I2C1: case PORT_SHT_I2C1: case PORT_INA219_I2C1:
    case PORT_ADS1115_I2C1: case PORT_AHT20_I2C1:
        return 1;
    default:
        return -1;
    }
}

// The address of these rows is the one of the device on the I2C bus. The others
// have a fixed or a found one, and may keep a channel in that field.
inline constexpr bool configuredI2cAddress(uint8_t port)
{
    switch (port)
    {
    case PORT_BME280_I2C0: case PORT_BME280_I2C1: case PORT_BMP280_I2C0: case PORT_BMP280_I2C1:
    case PORT_CCS811_I2C0: case PORT_CCS811_I2C1:
        return true;
    default:
        return false;
    }
}

inline bool usesSensorModbus(uint8_t port)
{
    switch (port)
    {
    case PORT_M701: case PORT_M702: case PORT_PZEM:
    case PORT_MODBUS_16: case PORT_MODBUS_32:
        return true;
    default:
        return false;
    }
}
