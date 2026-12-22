#pragma once
#include <cstdint>
using TickType_t=uint32_t;
constexpr int pdTRUE=1,pdPASS=1,errCOULD_NOT_ALLOCATE_REQUIRED_MEMORY=-1;
constexpr TickType_t portMAX_DELAY=UINT32_MAX;
#define pdMS_TO_TICKS(n) (n)
