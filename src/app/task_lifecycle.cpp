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
    // Only loopTask starts these workers. On a failed create, retry the missing
    // worker through the power coordinator, leaving every live task in place.
    if (taskAPRSHandle && taskAPRSPollHandle)
        return;
    if (!taskAPRSHandle && xTaskCreatePinnedToCore(taskAPRS, "taskAPRS", STACK_TASK_APRS,
                                                   nullptr, 2, &taskAPRSHandle, 0) != pdPASS)
    {
        taskAPRSHandle = nullptr;
        log_e("Failed to create APRS task");
        return;
    }

    startNetworkTask();
    startSensorTask();

    if (!taskAPRSPollHandle && xTaskCreatePinnedToCore(taskAPRSPoll, "taskAPRSPoll", STACK_TASK_APRSPOLL,
                                                       nullptr, 3, &taskAPRSPollHandle, 0) != pdPASS)
    {
        taskAPRSPollHandle = nullptr;
        log_e("Failed to create APRS poll task");
        return;
    }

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
