#pragma once
#include <cstddef>
#include <cstdint>

#define IRAM_ATTR
struct SPIClass {};
constexpr int MSBFIRST = 1, SPI_MODE0 = 0;
struct SPISettings { SPISettings(int, int, int) {} };
