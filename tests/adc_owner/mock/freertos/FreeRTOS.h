#pragma once

#include <condition_variable>
#include <mutex>
#include <stdint.h>

#ifndef configSUPPORT_STATIC_ALLOCATION
#define configSUPPORT_STATIC_ALLOCATION 1
#endif
#ifndef configUSE_MUTEXES
#define configUSE_MUTEXES 1
#endif

using BaseType_t = int;
using TickType_t = uint32_t;
using TaskHandle_t = void *;

struct StaticSemaphore_t {
    std::mutex mutex;
    std::condition_variable available;
    TaskHandle_t owner = nullptr;
};
using SemaphoreHandle_t = StaticSemaphore_t *;
constexpr BaseType_t pdTRUE = 1;
constexpr BaseType_t pdFALSE = 0;
#define pdMS_TO_TICKS(ms) (ms)

BaseType_t xPortInIsrContext();
