#pragma once

#include "../devices.h"
#include "../i2c_binding.h"

namespace fw::sensor {

inline bool isFixedI2c(I2cDriver driver)
{
    return driver == I2cDriver::Si || driver == I2cDriver::Ina;
}

InitOutcome initializeFixedI2c(const SensorInputs &inputs, I2cSensorSource source);
bool readFixedI2c(const Reading &reading, I2cSensorSource source);
void syncFixedI2c(const SensorInputs &inputs);
void invalidateFixedI2c();

} // namespace fw::sensor
