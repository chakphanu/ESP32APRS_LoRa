#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern TaskHandle_t taskNetworkHandle;
extern TaskHandle_t taskAPRSHandle;
extern TaskHandle_t taskAPRSPollHandle;
extern TaskHandle_t taskSerialHandle;
// Web and boot can both request the GNSS reader. Only a live handle is published.
TaskHandle_t gnssTaskHandle();
extern TaskHandle_t taskSensorHandle;

void startNetworkTask();
void startSensorTask();
bool stopSensorTask();

// Only loopTask starts and retries the requested boot workers.
bool bootTasksPending();
void startBootTasks();
