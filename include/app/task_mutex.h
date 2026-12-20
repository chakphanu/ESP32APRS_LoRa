#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <cstdlib>
#include <mutex>

namespace fw {
// Task context only. A blocking lock must either own the mutex or fail closed.
// Use try_lock for callers that must never wait.
class TaskMutex
{
    StaticSemaphore_t storage{};
    const SemaphoreHandle_t handle = xSemaphoreCreateMutexStatic(&storage);

public:
    TaskMutex() = default;
    TaskMutex(const TaskMutex &) = delete;
    TaskMutex &operator=(const TaskMutex &) = delete;

    void lock() noexcept
    {
        if (xSemaphoreTake(handle, portMAX_DELAY) != pdTRUE)
            std::abort();
    }

    bool try_lock() noexcept { return xSemaphoreTake(handle, 0) == pdTRUE; }

    void unlock() noexcept
    {
        if (xSemaphoreGive(handle) != pdTRUE)
            std::abort();
    }
};
} // namespace fw
