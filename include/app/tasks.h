#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern TaskHandle_t taskNetworkHandle;
extern TaskHandle_t taskAPRSHandle;
extern TaskHandle_t taskAPRSPollHandle;
extern TaskHandle_t taskSerialHandle;
extern TaskHandle_t taskGPSHandle;
extern TaskHandle_t taskSensorHandle;

void startNetworkTask();
void startSensorTask();
void stopSensorTask();

void startBootTasks();
