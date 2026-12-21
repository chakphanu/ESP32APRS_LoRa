#pragma once
#include "FreeRTOS.h"
struct StaticSemaphore_t {
    TaskHandle_t holder = nullptr;
};
using SemaphoreHandle_t = StaticSemaphore_t *;
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *);
BaseType_t xSemaphoreTake(SemaphoreHandle_t, TickType_t);
BaseType_t xSemaphoreGive(SemaphoreHandle_t);
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t);
