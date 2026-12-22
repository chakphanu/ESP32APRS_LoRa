#pragma once
#include "FreeRTOS.h"
struct Worker;
using TaskHandle_t=Worker *;
int xTaskCreatePinnedToCore(void (*fn)(void *),const char *name,unsigned stack,void *arg,int priority,TaskHandle_t *out,int core);
void vTaskDelete(TaskHandle_t);
void vTaskDelay(unsigned);
