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
#include "row_table.h"
#include "devices.h"
#include "adc.h"
#include "local_inputs.h"
#include "sensor_drivers.h"
#include "i2c/axp2101.h"
#include "board/adc.h"
#include "board/profile.h"
#include <Arduino.h>
#include <cmath>

using fw::sensor::InitOutcome;

SensorData sen[SENSOR_NUMBER];

namespace {
// The battery is measured by the PMU where there is one.
bool readBoardBattery(const fw::sensor::Reading &reading)
{
    if constexpr (!fw::sensor::selected::battery)
        return false;
    else if constexpr (fw::board::pmuMeasuresBattery)
        return fw::sensor::readAxp2101Battery(reading);
    else
        return fw::sensor::readBattery(reading);
}
} // namespace

void fw::sensor::dumpSensorData(const SensorInputs &inputs)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (inputs.sensor[i].enable && sen[i].visable)
        {
            log_d("SENSOR#%d %s: %.3f %s\tAvg: %.3f %s", i+1, inputs.sensor[i].parm, sen[i].sample, inputs.sensor[i].unit, sen[i].average, inputs.sensor[i].unit);
        }
    }
}

bool fw::sensor::Reading::publish(int row, Measured value) const
{
    if (!accepts(row))
        return false;
    if (value.unit() != quantityOf(inputs.sensor[row].type).unit)
    {
        fail(row);
        return false;
    }
    return apply(row, value.value(), ReadingMode::Replace, value.atLimit());
}

bool fw::sensor::Reading::publishRaw(int row, double raw, ReadingMode mode) const
{
    return apply(row, raw, mode, false);
}

bool fw::sensor::Reading::apply(int row, double raw, ReadingMode mode, bool atLimit) const
{
    if (!accepts(row))
        return false;
    const auto &policy = inputs.sensor[row];
    if (!std::isfinite(applyEquation(policy.eqns, raw)))
    {
        fail(row);
        return false;
    }
    return core_.apply(ticket_, row, policy.samplerate, policy.averagerate,
                       policy.eqns, mode, raw, millis(), atLimit);
}

bool fw::sensor::Reading::fail(int row) const
{
    if (!accepts(row))
        return false;
    const auto retryDue = sharedRetryTriggers(inputs, trigger());
    return core_.fail(ticket_, row, millis(), retryDue);
}

bool fw::sensor::Reading::invalidate(int row) const
{
    return core_.invalidate(ticket_, row, millis());
}

bool fw::sensor::readDevice(const Reading &reading)
{
    const int cfgIdx = reading.trigger();
    if (cfgIdx < 0 || cfgIdx >= SENSOR_NUMBER)
        return false;
    const auto &inputs = reading.inputs;
    uint8_t port = inputs.sensor[cfgIdx].port;
    // A local input that is not in this product leaves the switch and reads nothing.
    switch (port)
    {
    case PORT_ADC:
        if constexpr (selected::adc)
            return readAdc(reading);
        break;
    case PORT_SAT_NUM:
    case PORT_SAT_HDOP:
        if constexpr (selected::gnss_sensor)
            return readGnss(reading);
        break;
    case PORT_BATTERY:
        return readBoardBattery(reading);
    case PORT_CPU_TEMP:
        if constexpr (selected::cpu_temperature)
            return readCpuTemperature(reading);
        break;
    case PORT_CNT_0:
    case PORT_CNT_1:
        if constexpr (selected::pulse)
            return readPulse(reading, port);
        break;
    case PORT_LOGIC:
        if constexpr (selected::logic)
            return readLogic(reading);
        break;
    case PORT_DS1820:
        // Legacy one-wire stub reports success when enabled without sampling.
        return inputs.onewire_enable;

    default:
        if (sensorI2cController(port) >= 0)
            return readI2cSensor(reading);
        if constexpr (selected::modbus)
            if (usesSensorModbus(port))
                return readModbusSensor(reading);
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
    if constexpr (selected::pulse)
        if (sensor.port == PORT_CNT_0 || sensor.port == PORT_CNT_1)
            return initializePulse(sensor);
    if (sensorI2cController(sensor.port) >= 0)
        return initializeI2cSensor(inputs, row);
    return InitOutcome::Attempted;
}

void fw::sensor::setupFixedSensors()
{
    // A concurrent battery read may occupy the owner during wake. Retry
    // once without repeating fixed setup or blocking unrelated devices.
    if (!fw::board::resumeAnalogPins() && !fw::board::resumeAnalogPins())
        log_e("Could not restore all analog inputs");

    if constexpr (fw::board::hasFan)
        fanInit();
}
