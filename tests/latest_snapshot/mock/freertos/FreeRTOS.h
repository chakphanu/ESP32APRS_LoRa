#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>

using TickType_t = uint32_t;
using StaticSemaphore_t = std::timed_mutex;
using SemaphoreHandle_t = StaticSemaphore_t *;

constexpr int pdTRUE = 1;
inline bool failCreation = false;
inline unsigned creations = 0;
