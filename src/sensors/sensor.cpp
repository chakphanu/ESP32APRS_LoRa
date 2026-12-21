/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "sensor.h"
#include "devices.h"
#include "adc.h"
#include "local_inputs.h"
#include "board/adc.h"
#include <Arduino.h>

using fw::sensor::InitOutcome;

SensorData sen[SENSOR_NUMBER];

void fw::sensor::dumpSensorData(const SensorInputs &inputs)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (inputs.sensor[i].enable && sen[i].visable)
        {
            log_d("SENSOR#%d %s: %.1f %s\tAvg: %.1f %s", i+1, inputs.sensor[i].parm, sen[i].sample, inputs.sensor[i].unit, sen[i].average, inputs.sensor[i].unit);
        }
    }
}

bool fw::sensor::Reading::sample(int row, double raw, ReadingMode mode) const
{
    if (!accepts(row))
        return false;
    const auto &policy = inputs.sensor[row];
    return core_.apply(ticket_, row, policy.samplerate, policy.averagerate,
                       policy.eqns, mode, raw, millis());
}

bool fw::sensor::Reading::fail(int row) const
{
    return accepts(row) && core_.fail(ticket_, row, millis());
}

bool fw::sensor::readDevice(const Reading &reading)
{
    const int cfgIdx = reading.trigger();
    if (cfgIdx < 0 || cfgIdx >= SENSOR_NUMBER)
        return false;
    const auto &inputs = reading.inputs;
    uint8_t port = inputs.sensor[cfgIdx].port;
    switch (port)
    {
    case PORT_ADC:
        return readAdc(reading);
    case PORT_M701: case PORT_M702: case PORT_PZEM:
    case PORT_MODBUS_16: case PORT_MODBUS_32:
        return readModbusSensor(reading);
    case PORT_BME280_I2C0: case PORT_BME280_I2C1:
    case PORT_BMP280_I2C0: case PORT_BMP280_I2C1:
    case PORT_SI7021_I2C0: case PORT_SI7021_I2C1:
    case PORT_CCS811_I2C0: case PORT_CCS811_I2C1:
    case PORT_INA219_I2C0: case PORT_INA219_I2C1:
    case PORT_SHT_I2C0: case PORT_SHT_I2C1:
    case PORT_AHT20_I2C0: case PORT_AHT20_I2C1:
    case PORT_MCP342x_I2C0: case PORT_ADS1115_I2C0:
        return readI2cSensor(reading);
    case PORT_SAT_NUM:
    case PORT_SAT_HDOP:
        return readGnss(reading);
    case PORT_BATTERY:
        return readBattery(reading);
    case PORT_CPU_TEMP:
        readCpuTemperature(reading);
        break;
    case PORT_CNT_0:
    case PORT_CNT_1:
        return readPulse(reading, port);
    case PORT_LOGIC:
        return readLogic(reading);
    case PORT_DS1820:
        // Legacy one-wire stub reports success when enabled without sampling.
        return inputs.onewire_enable;

    default:
        log_d("Sensor Not config");
        break;
    }

    return false;
}

InitOutcome fw::sensor::initializeDevice(const SensorInputs &inputs, int row)
{
    if (row < 0 || row >= SENSOR_NUMBER)
        return InitOutcome::Attempted;
    const auto &sensor = inputs.sensor[row];
    switch (sensor.port)
    {
    case PORT_CNT_0:
    case PORT_CNT_1:
        return initializePulse(sensor);
    case PORT_BME280_I2C0: case PORT_BME280_I2C1:
    case PORT_BMP280_I2C0: case PORT_BMP280_I2C1:
    case PORT_SI7021_I2C0: case PORT_SI7021_I2C1:
    case PORT_CCS811_I2C0: case PORT_CCS811_I2C1:
    case PORT_INA219_I2C0: case PORT_INA219_I2C1:
    case PORT_SHT_I2C0: case PORT_SHT_I2C1:
    case PORT_AHT20_I2C0: case PORT_AHT20_I2C1:
    case PORT_MCP342x_I2C0: case PORT_ADS1115_I2C0: case PORT_ADS1115_I2C1:
        return initializeI2cSensor(inputs, row);
    }
    return InitOutcome::Attempted;
}

void fw::sensor::setupFixedSensors()
{
    // A concurrent battery read may occupy the owner during wake. Retry
    // once without repeating fixed setup or blocking unrelated devices.
    if (!fw::board::resumeAnalogPins() && !fw::board::resumeAnalogPins())
        log_e("Could not restore all analog inputs");

#if defined(T_BEAM_S3_1W)
    fanInit();
#endif
}
