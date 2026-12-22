#pragma once

#include <freertos/FreeRTOS.h>
#include <atomic>
#include <thread>

inline std::atomic<unsigned> taskDelays{0};

inline void vTaskDelay(unsigned)
{
    assert(!locked);
    ++taskDelays;
    std::this_thread::yield();
}
