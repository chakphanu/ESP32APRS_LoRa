#include <Arduino.h>
#include "main.h"
#include "app/tasks.h"
#include "network/wifi.h"
#include "sensor.h"
#include "sensors/lifecycle.h"
#include "sensors/snapshot.h"
#include "core/chip.h"

TaskHandle_t taskNetworkHandle;
TaskHandle_t taskAPRSHandle;
TaskHandle_t taskAPRSPollHandle;
TaskHandle_t taskSerialHandle;
TaskHandle_t taskGPSHandle;
TaskHandle_t taskSensorHandle = nullptr;

// Boot and Mode B wake use the same network task settings.
void startNetworkTask()
{
    if (taskNetworkHandle)
        return;
    networkIdle = false;
    constexpr int priority = fw::chip::xtensa ? 0 : 1, core = fw::chip::xtensa ? 1 : 0;
    if (xTaskCreatePinnedToCore(taskNetwork, "taskNetwork", STACK_TASK_NETWORK, nullptr,
                                priority, &taskNetworkHandle, core) != pdPASS)
    {
        taskNetworkHandle = nullptr;
        log_e("Failed to create network task");
    }
}

// Boot and Mode B wake use the same stack, priority and core.
void startSensorTask()
{
    if (taskSensorHandle)
        return;
    constexpr int priority = fw::chip::xtensa ? 1 : 4, core = fw::chip::xtensa ? 1 : 0;
    fw::sensor::prepareStart();
    if (xTaskCreatePinnedToCore(taskSensor, "taskSensor", STACK_TASK_SENSOR, nullptr,
                                priority, &taskSensorHandle, core) != pdPASS)
    {
        taskSensorHandle = nullptr;
        fw::sensor::stopped();
        log_e("Failed to create sensor task");
    }
}

bool stopSensorTask()
{
    if (!taskSensorHandle || !fw::sensor::parked())
        return false;
    vTaskDelete(taskSensorHandle);
    taskSensorHandle = nullptr;
    fw::sensor::withdrawSnapshots();
    fw::sensor::stopped();
    return true;
}

void startBootTasks()
{
    // Task 1
    xTaskCreatePinnedToCore(
        taskAPRS,        /* Function to implement the task */
        "taskAPRS",      /* Name of the task */
        STACK_TASK_APRS, /* Stack size in byte (ESP-IDF) */
        NULL,            /* Task input parameter */
        2,               /* Priority of the task */
        &taskAPRSHandle, /* Task handle. */
        0);              /* Core where the task should run */

    // Task 2
    startNetworkTask();
    startSensorTask();

    xTaskCreatePinnedToCore(
        taskAPRSPoll,        /* Function to implement the task */
        "taskAPRSPoll",      /* Name of the task */
        STACK_TASK_APRSPOLL, /* Stack size in byte (ESP-IDF) */
        NULL,                /* Task input parameter */
        3,                   /* Priority of the task */
        &taskAPRSPollHandle, /* Task handle. */
        0);                  /* Core where the task should run */

    if (config.gnss_enable)
        gnssStartTask();

    // if (config.ext_tnc_enable || (config.wx_en && (config.wx_channel > 0 && config.wx_channel < 4)))
    if (config.ext_tnc_enable)
    {
        if (xTaskCreatePinnedToCore(
            taskSerial,        /* Function to implement the task */
            "taskSerial",      /* Name of the task */
            STACK_TASK_SERIAL, /* Stack size in byte (ESP-IDF) */
            NULL,              /* Task input parameter */
            6,                 /* Priority of the task */
            &taskSerialHandle, /* Task handle. */
            0) != pdPASS)      /* Core where the task should run */
        {
            taskSerialHandle = nullptr;
            log_e("Failed to create serial task");
        }
    }
}
