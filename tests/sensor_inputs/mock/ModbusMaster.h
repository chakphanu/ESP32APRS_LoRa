#pragma once
#include "drivers.h"
#include <cstdlib>

// This mock supplies transaction results directly. sensor_datasheets uses real frames.
inline uint16_t crc16_update(uint16_t, uint8_t) { std::abort(); }
