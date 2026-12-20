#include <Arduino.h>
#include "main.h"
#include "app/tasks.h"
#include "network/wifi.h"
#include "sensor.h"

// Boot and Mode B wake use the same network task settings.
void startNetworkTask()
{
#ifdef __XTENSA__
    xTaskCreatePinnedToCore(
        taskNetwork,        /* Function to implement the task */
        "taskNetwork",      /* Name of the task */
        STACK_TASK_NETWORK, /* Stack size in byte (ESP-IDF) */
        NULL,               /* Task input parameter */
        0,                  /* Priority of the task */
        &taskNetworkHandle, /* Task handle. */
        1);                 /* Core where the task should run */
#else
    xTaskCreatePinnedToCore(
        taskNetwork,        /* Function to implement the task */
        "taskNetwork",      /* Name of the task */
        STACK_TASK_NETWORK, /* Stack size in byte (ESP-IDF) */
        NULL,               /* Task input parameter */
        1,                  /* Priority of the task */
        &taskNetworkHandle, /* Task handle. */
        0);                 /* Core where the task should run */
#endif
}

// Boot and Mode B wake use the same stack, priority and core.
void startSensorTask()
{
    if (taskSensorHandle)
        return;
#ifdef __XTENSA__
    constexpr int priority = 1, core = 1;
#else
    constexpr int priority = 4, core = 0;
#endif
    if (xTaskCreatePinnedToCore(taskSensor, "taskSensor", STACK_TASK_SENSOR, nullptr,
                                priority, &taskSensorHandle, core) != pdPASS)
    {
        taskSensorHandle = nullptr;
        log_e("Failed to create sensor task");
    }
}

void stopSensorTask()
{
    if (taskSensorHandle)
    {
        vTaskDelete(taskSensorHandle);
        taskSensorHandle = nullptr;
    }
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
