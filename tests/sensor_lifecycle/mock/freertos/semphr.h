#pragma once

#include <freertos/FreeRTOS.h>

using TickType_t = unsigned long;
struct StaticSemaphore_t { bool held = false; };
using SemaphoreHandle_t = StaticSemaphore_t *;

inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    return storage;
}

inline int xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t)
{
    if (mutex->held)
        return 0;
    mutex->held = true;
    return pdTRUE;
}

inline void xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex->held);
    mutex->held = false;
}
