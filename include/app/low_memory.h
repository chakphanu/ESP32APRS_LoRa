#pragma once

#include "core/chip.h"
#include <cstdint>

// With less free heap for half a minute the device restarts. The pages of the web take about
// 15 kB for a moment, and no TLS runs here. Not measured on RISC-V, so its old limit stays.
inline constexpr uint32_t restartBelowHeap = fw::chip::xtensa ? 40000 : 80000;
