#pragma once

#include "../../../../include/board/tsens.h"
#include <Arduino.h>

namespace fw::board {
namespace fake {
inline float chipCelsius = 37.5f;
inline bool tempAvailable = true;
inline unsigned chipReads = 0;
} // namespace fake
inline bool readChipTemperature(float &value, TemperatureUse use)
{
    ++fake::chipReads;
    ioPoint("tsens.read", int(use));
    if (!fake::tempAvailable || !std::isfinite(fake::chipCelsius)) return false;
    value = fake::chipCelsius;
    return true;
}
} // namespace fw::board
