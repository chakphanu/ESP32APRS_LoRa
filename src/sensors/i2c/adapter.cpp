/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "../devices.h"
#include "../i2c_binding.h"
#include "addressed.h"
#include "sensor_drivers.h"
#include <Arduino.h>

using fw::sensor::Reading;
using fw::sensor::InitOutcome;
using fw::sensor::Family;

InitOutcome fw::sensor::initializeI2cSensor(const SensorInputs &inputs, int row)
{
    const auto source = fw::sensor::i2cSensorSource(inputs.sensor[row]);
    if (source.family == Family::none || source.controller >= SOC_I2C_NUM)
        return InitOutcome::Attempted;
    if (!(source.controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable))
        return InitOutcome::Attempted;
    const unsigned family = unsigned(source.family);
    if (addressedDrivers[family])
        return initializeAddressedI2c(inputs, source);
    if (i2cDrivers[family])
        return i2cDrivers[family]->initialize(inputs, source);
    return InitOutcome::Attempted; // Not in this product.
}

bool fw::sensor::readI2cSensor(const Reading &reading)
{
    const int row = reading.trigger();
    const auto &inputs = reading.inputs;
    const auto source = fw::sensor::i2cSensorSource(inputs.sensor[row]);
    if (source.family == Family::none || source.controller >= SOC_I2C_NUM)
        return false;
    const unsigned family = unsigned(source.family);
    if (addressedDrivers[family])
        return readAddressedI2c(reading, source);
    return i2cDrivers[family] && i2cDrivers[family]->read(reading, source);
}

void fw::sensor::syncI2cInputs(const SensorInputs &inputs)
{
    syncAddressedI2c(inputs);
    for (unsigned family = 0; family < familyCount; ++family) {
        if (!i2cDrivers[family])
            continue;
        for (int controller = 0;
             controller < families[family].portCount && controller < SOC_I2C_NUM; ++controller)
            if (!hasI2cRows(inputs, Family(family), controller))
                i2cDrivers[family]->invalidate(controller);
    }
}

void fw::sensor::invalidateI2cDevices()
{
    invalidateAddressedI2c();
    for (unsigned family = 0; family < familyCount; ++family) {
        if (!i2cDrivers[family])
            continue;
        for (int controller = 0;
             controller < families[family].portCount && controller < SOC_I2C_NUM; ++controller)
            i2cDrivers[family]->invalidate(controller);
    }
}
