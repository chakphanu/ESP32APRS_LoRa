#pragma once

#include "../devices.h"
#include "../i2c_binding.h"

namespace fw::sensor::ads1115 {

InitOutcome initialize(const SensorInputs &inputs, I2cSensorSource source);
bool read(const Reading &reading, I2cSensorSource source);
void invalidate(int controller);

} // namespace fw::sensor::ads1115
