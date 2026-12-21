#pragma once

#include "FreeRTOS.h"

inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    if (mock::failMutex)
        return nullptr;
    mock::positionMutex = storage;
    return storage;
}

inline BaseType_t xSemaphoreTake(SemaphoreHandle_t sem, TickType_t wait)
{
    assert(sem && !mock::ownsLock);
    ++mock::attempts;
    if (wait == 0 && !sem->mutex.try_lock())
        return pdFALSE;
    if (wait == portMAX_DELAY)
        sem->mutex.lock();
    if (wait != 0 && wait != portMAX_DELAY &&
        !sem->mutex.try_lock_for(std::chrono::milliseconds(wait)))
        return pdFALSE;
    mock::ownsLock = true;
    return pdTRUE;
}

inline BaseType_t xSemaphoreGive(SemaphoreHandle_t sem)
{
    assert(sem && mock::ownsLock);
    mock::ownsLock = false;
    sem->mutex.unlock();
    return pdTRUE;
}
