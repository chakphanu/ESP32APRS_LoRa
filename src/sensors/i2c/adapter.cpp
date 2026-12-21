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
#include "fixed.h"
#include "aht20.h"
#include "sht.h"
#include "mcp342x.h"
#include "ads1115.h"
#include <Arduino.h>

using fw::sensor::Reading;
using fw::sensor::InitOutcome;
using fw::sensor::I2cDriver;

InitOutcome fw::sensor::initializeI2cSensor(const SensorInputs &inputs, int row)
{
    const auto source = fw::sensor::i2cSensorSource(inputs.sensor[row]);
    if (source.driver == I2cDriver::Count || source.controller >= SOC_I2C_NUM)
        return InitOutcome::Attempted;
    if (!(source.controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable))
        return InitOutcome::Attempted;
    if (isAddressedI2c(source.driver))
        return initializeAddressedI2c(inputs, source);
    if (isFixedI2c(source.driver))
        return initializeFixedI2c(inputs, source);
    switch (source.driver) {
    case I2cDriver::Sht:
        return sht::initialize(inputs, source);
    case I2cDriver::Aht:
        return aht20::initialize(inputs, source);
    case I2cDriver::Mcp:
        return mcp342x::initialize(inputs, source);
    case I2cDriver::Ads:
        return ads1115::initialize(inputs, source);
    default:
        return InitOutcome::Attempted;
    }
}

bool fw::sensor::readI2cSensor(const Reading &reading)
{
    const int row = reading.trigger();
    const auto &inputs = reading.inputs;
    const auto source = fw::sensor::i2cSensorSource(inputs.sensor[row]);
    if (source.driver == I2cDriver::Count || source.controller >= SOC_I2C_NUM)
        return false;
    if (isAddressedI2c(source.driver))
        return readAddressedI2c(reading, source);
    if (isFixedI2c(source.driver))
        return readFixedI2c(reading, source);
    switch (source.driver) {
    case I2cDriver::Sht:
        return sht::read(reading, source);
    case I2cDriver::Aht:
        return aht20::read(reading, source);
    case I2cDriver::Mcp:
        return mcp342x::read(reading, source);
    case I2cDriver::Ads:
        return ads1115::read(reading, source);
    default:
        return false;
    }
}

void fw::sensor::syncI2cInputs(const SensorInputs &inputs)
{
    syncAddressedI2c(inputs);
    syncFixedI2c(inputs);
    for (int controller = 0; controller < SOC_I2C_NUM; ++controller) {
        if (controller == 0 && !hasI2cRows(inputs, I2cDriver::Mcp, controller))
            mcp342x::invalidate(controller);
        if (!hasI2cRows(inputs, I2cDriver::Aht, controller))
            aht20::invalidate(controller);
        if (!hasI2cRows(inputs, I2cDriver::Ads, controller))
            ads1115::invalidate(controller);
        if (!hasI2cRows(inputs, I2cDriver::Sht, controller))
            sht::invalidate(controller);
    }
}

void fw::sensor::invalidateI2cDevices()
{
    invalidateAddressedI2c();
    invalidateFixedI2c();
    mcp342x::invalidate(0);
    for (int controller = 0; controller < SOC_I2C_NUM; ++controller) {
        aht20::invalidate(controller);
        ads1115::invalidate(controller);
        sht::invalidate(controller);
    }
}
