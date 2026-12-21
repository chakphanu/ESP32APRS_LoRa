#pragma once
#include <cstdint>
using TickType_t = uint32_t;
using TaskHandle_t = void *;
using BaseType_t = int;
constexpr BaseType_t pdTRUE = 1;
constexpr BaseType_t pdFALSE = 0;
#define pdMS_TO_TICKS(ms) ((ms) / 10U)
