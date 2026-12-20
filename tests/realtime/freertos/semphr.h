#pragma once
#include "FreeRTOS.h"

inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage) { return storage; }
inline int xSemaphoreTake(SemaphoreHandle_t handle, unsigned wait)
{
    assert(wait == portMAX_DELAY && !locked);
    handle->lock();
    locked = true;
    return pdTRUE;
}
inline int xSemaphoreGive(SemaphoreHandle_t handle)
{
    assert(locked);
    locked = false;
    handle->unlock();
    return pdTRUE;
}
