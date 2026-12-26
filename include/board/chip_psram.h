#pragma once

#include <cstdint>

namespace fw::board {

// The PSRAM in the package of the chip in bytes, as its eFuses say, also when the
// firmware does not use it. 0 is none, -1 is not known. Only the ESP32-S3 tells.
int32_t chipPsramBytes();

} // namespace fw::board
