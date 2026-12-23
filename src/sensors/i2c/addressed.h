#pragma once

#include "../devices.h"
#include "../i2c_binding.h"

namespace fw::sensor {

InitOutcome initializeAddressedI2c(const SensorInputs &inputs, I2cSensorSource source);
bool readAddressedI2c(const Reading &reading, I2cSensorSource source);
void syncAddressedI2c(const SensorInputs &inputs);
void invalidateAddressedI2c();

} // namespace fw::sensor
