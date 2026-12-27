#include <Arduino.h>
#include "main.h"
#include "app/tasks.h"
#include "config_persistence.h"
#include "gnss/task.h"
#include "network/wifi.h"
#include "sensor.h"
#include "sensors/lifecycle.h"
#include "sensors/snapshot.h"
#include "core/chip.h"

TaskHandle_t taskNetworkHandle;
TaskHandle_t taskAPRSHandle;
TaskHandle_t taskAPRSPollHandle;
TaskHandle_t taskSerialHandle;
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

// A pending request ends when its worker starts or the feature is disabled.
// Mode B replaces only the network and sensor workers.
static bool serialPending = true;
static bool gnssPending = true;

bool bootTasksPending()
{
    return !taskAPRSHandle || !taskAPRSPollHandle || serialPending || gnssPending;
}

void startBootTasks()
{
    // Only loopTask starts these workers. On a failed create, retry the missing
    // worker through the power coordinator, leaving every live task in place.
    if (!bootTasksPending())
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

    {
        const fw::settings::Read read;
        if (!read && fw::settings::editsAvailable())
            return;
        gnssPending = gnssPending && config.gnss_enable;
        serialPending = serialPending && config.ext_tnc_enable && !taskSerialHandle;
    }

    if (gnssPending)
        gnssPending = !gnssEnsureTask();

    if (serialPending)
    {
        if (xTaskCreatePinnedToCore(taskSerial, "taskSerial", STACK_TASK_SERIAL, nullptr,
                                    6, &taskSerialHandle, 0) != pdPASS)
        {
            taskSerialHandle = nullptr;
            log_e("Failed to create serial task");
            return;
        }
        serialPending = false;
    }
}
