#pragma once

#include "board/profile.h"

namespace fw::board {

inline constexpr int batteryAdcPin = profile.battery.pin;
inline constexpr int batteryGatePin = profile.battery.gate;
inline constexpr int fanAdcPin = profile.fan.ntc;

} // namespace fw::board
