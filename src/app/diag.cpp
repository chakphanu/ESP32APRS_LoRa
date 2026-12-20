#include "diag.h"

#include "main.h"
#include "app/tasks.h"

// Minimum free stack (in bytes) each task has ever had. ESP-IDF counts task
// stacks in bytes and uxTaskGetStackHighWaterMark() returns bytes as well, so
// a task whose value gets close to 0 is dangerously close to the canary.
// Aim for at least ~25% of STACK_TASK_* still free at the worst moment.
void logTaskStacks()
{
    struct
    {
        const char *name;
        TaskHandle_t handle;
        uint32_t size;
    } tasks[] = {
        {"LOOP", xTaskGetCurrentTaskHandle(), getArduinoLoopTaskStackSize()},
        {"APRS", taskAPRSHandle, STACK_TASK_APRS},
        {"NET", taskNetworkHandle, STACK_TASK_NETWORK},
        {"SENSOR", taskSensorHandle, STACK_TASK_SENSOR},
        {"POLL", taskAPRSPollHandle, STACK_TASK_APRSPOLL},
        {"GPS", taskGPSHandle, STACK_TASK_GPS},
        {"SERIAL", taskSerialHandle, STACK_TASK_SERIAL},
    };

    char line[224];
#if defined(__XTENSA__)
    const char *arch = "XTENSA";
#else
    const char *arch = "RISC-V";
#endif
    int len = snprintf(line, sizeof(line), "Stack free/total (byte) [%s]:", arch);
    for (size_t i = 0; i < sizeof(tasks) / sizeof(tasks[0]); i++)
    {
        if (tasks[i].handle == NULL || len >= (int)sizeof(line) - 1)
            continue;
        UBaseType_t freeBytes = uxTaskGetStackHighWaterMark(tasks[i].handle);
        len += snprintf(line + len, sizeof(line) - len, " %s=%u/%u", tasks[i].name,
                        (unsigned int)freeBytes, (unsigned int)tasks[i].size);
        if (freeBytes < STACK_TASK_WARN)
            log_e("Stack almost full: %s free %u of %u byte", tasks[i].name,
                  (unsigned int)freeBytes, (unsigned int)tasks[i].size);
    }
    log_d("%s", line);
}
