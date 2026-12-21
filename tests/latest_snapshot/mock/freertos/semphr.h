#pragma once

#include "FreeRTOS.h"

inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    ++creations;
    return failCreation ? nullptr : storage;
}

inline int xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks)
{
    return ticks ? mutex->try_lock_for(std::chrono::milliseconds(ticks)) : mutex->try_lock();
}

inline void xSemaphoreGive(SemaphoreHandle_t mutex)
{
    mutex->unlock();
}
