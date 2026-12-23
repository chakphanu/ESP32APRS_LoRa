#pragma once

#include <mutex>
#include <stdint.h>

using SemaphoreHandle_t = std::mutex *;
using TickType_t = uint32_t;
inline bool xSemaphoreTake(SemaphoreHandle_t lock, uint32_t wait)
{
    if (!wait)
        return lock->try_lock();
    lock->lock();
    return true;
}
inline void xSemaphoreGive(SemaphoreHandle_t lock) { lock->unlock(); }
struct StaticSemaphore_t
{
    std::mutex mutex;
};
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage) { return &storage->mutex; }
