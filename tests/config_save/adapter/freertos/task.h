#pragma once

#include "FreeRTOS.h"
#include <atomic>

namespace mock {

inline std::atomic<bool> delayed{false};

} // namespace mock

inline TaskHandle_t xTaskGetCurrentTaskHandle()
{
    return std::this_thread::get_id();
}

inline void vTaskDelay(TickType_t ticks)
{
    assert(!mock::ownsDataLock && ticks == 1);
    mock::delayed = true;
    std::this_thread::yield();
}
