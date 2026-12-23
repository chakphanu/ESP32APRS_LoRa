#pragma once
#include "freertos/FreeRTOS.h"

using TaskHandle_t = void *;

BaseType_t xTaskCreatePinnedToCore(void (*task)(void *), const char *name, uint32_t stack,
                                   void *arg, unsigned priority, TaskHandle_t *handle,
                                   BaseType_t core);
TaskHandle_t xTaskGetCurrentTaskHandle();
void xTaskNotifyGive(TaskHandle_t task);
uint32_t ulTaskNotifyTake(BaseType_t clear, uint32_t wait);
void vTaskDelete(TaskHandle_t task);
