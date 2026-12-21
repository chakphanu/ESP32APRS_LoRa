#pragma once

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <mutex>

using BaseType_t = int;
using TickType_t = uint32_t;
constexpr BaseType_t pdTRUE = 1;
constexpr BaseType_t pdFALSE = 0;
constexpr TickType_t portMAX_DELAY = UINT32_MAX;

struct StaticSemaphore_t
{
    std::timed_mutex mutex;
};
using SemaphoreHandle_t = StaticSemaphore_t *;

namespace mock {

inline bool failMutex = false;
inline SemaphoreHandle_t positionMutex = nullptr;
inline std::atomic<unsigned> attempts{0};
inline thread_local bool ownsLock = false;

} // namespace mock
