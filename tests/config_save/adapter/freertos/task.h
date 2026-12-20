#pragma once

#include "FreeRTOS.h"

inline TaskHandle_t xTaskGetCurrentTaskHandle()
{
    return std::this_thread::get_id();
}
