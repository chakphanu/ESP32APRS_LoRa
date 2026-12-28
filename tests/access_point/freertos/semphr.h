#pragma once
#include "FreeRTOS.h"

inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage) { return mockMutex = storage; }
inline int xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait)
{
    mockWait = wait;
    if (mutex->taken)
        return 0;
    mutex->taken = true;
    return pdTRUE;
}
inline int xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex->taken);
    mutex->taken = false;
    return pdTRUE;
}
