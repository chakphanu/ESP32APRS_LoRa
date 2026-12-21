#pragma once
#include <cstdint>
namespace fw::board {
bool readPmuBattery(uint16_t *millivolts, int *percent);
}
