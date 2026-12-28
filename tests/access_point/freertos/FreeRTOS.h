#pragma once
// One mutex that remembers who has it and how long the last one would have waited.
#include <cassert>
#include <cstdint>

struct StaticSemaphore_t
{
    bool taken = false;
};
using SemaphoreHandle_t = StaticSemaphore_t *;
using TickType_t = uint32_t;
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)

inline StaticSemaphore_t *mockMutex;
inline TickType_t mockWait;
