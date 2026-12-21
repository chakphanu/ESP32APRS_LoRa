#pragma once

#include "../devices.h"
#include "../i2c_binding.h"

namespace fw::sensor {

inline bool isAddressedI2c(I2cDriver driver)
{
    return driver == I2cDriver::Bme || driver == I2cDriver::Bmp || driver == I2cDriver::Ccs;
}

InitOutcome initializeAddressedI2c(const SensorInputs &inputs, I2cSensorSource source);
bool readAddressedI2c(const Reading &reading, I2cSensorSource source);
void syncAddressedI2c(const SensorInputs &inputs);
void invalidateAddressedI2c();

} // namespace fw::sensor
