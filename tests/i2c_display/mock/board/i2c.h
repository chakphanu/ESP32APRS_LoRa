#pragma once
#include <Arduino.h>
#include "bus/i2c_device.h"

namespace fw::board {
fw::bus::I2cDevice displayDevice(int address);
}
