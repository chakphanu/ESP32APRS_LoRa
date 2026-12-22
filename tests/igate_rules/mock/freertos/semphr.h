#pragma once

#include <mutex>

using StaticSemaphore_t = std::mutex;
using SemaphoreHandle_t = std::mutex *;
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *lock) { return lock; }
inline int xSemaphoreTake(SemaphoreHandle_t lock, uint32_t wait)
{
    if (!wait)
        return lock->try_lock();
    lock->lock();
    return pdTRUE;
}
inline int xSemaphoreGive(SemaphoreHandle_t lock)
{
    lock->unlock();
    return pdTRUE;
}
