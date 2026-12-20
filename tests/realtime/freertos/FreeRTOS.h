#pragma once
#include <cassert>
#include <mutex>

using StaticSemaphore_t = std::mutex;
using SemaphoreHandle_t = StaticSemaphore_t *;
constexpr unsigned portMAX_DELAY = ~0u;
constexpr int pdTRUE = 1;
inline thread_local bool locked = false;
