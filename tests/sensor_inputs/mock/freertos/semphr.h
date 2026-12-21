#pragma once
#include "Arduino.h"

using TickType_t = unsigned long;
using StaticSemaphore_t = Semaphore;
inline SemaphoreHandle_t snapshotTestMutex = nullptr;
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    storage->bus = -1;
    snapshotTestMutex = storage;
    return storage;
}
