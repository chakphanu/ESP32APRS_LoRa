#pragma once

#include "bus/i2c_device.h"

void initPrimaryI2c();
void initSecondaryI2c();

namespace fw::board {

// The OLED uses the approved primary bus selected at boot. Later settings
// changes do not move the display to a different physical bus.
bus::I2cDevice displayDevice(int address);

} // namespace fw::board
