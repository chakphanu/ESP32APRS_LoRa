#pragma once

#include "FreeRTOS.h"
#include <mutex>

using StaticSemaphore_t = std::mutex;
using SemaphoreHandle_t = std::mutex *;
extern bool busy;
inline auto xSemaphoreCreateMutexStatic(StaticSemaphore_t *m) { return m; }
inline void (*beforeSocketTake)() = nullptr;
inline int xSemaphoreTake(SemaphoreHandle_t m, int)
{
    assert(!activityLocked);
    if (beforeSocketTake)
    {
        const auto hook = beforeSocketTake;
        beforeSocketTake = nullptr;
        hook();
    }
    return !busy && m->try_lock();
}
inline void xSemaphoreGive(SemaphoreHandle_t m) { m->unlock(); }
