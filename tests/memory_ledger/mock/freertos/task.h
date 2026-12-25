#pragma once
#include "FreeRTOS.h"
#include <cstring>
#include <string>
#include <vector>

struct MockTask
{
    std::string name;
    uint32_t free;
};
inline std::vector<MockTask> mockTasks;

using TaskHandle_t = MockTask *;
struct TaskStatus_t
{
    TaskHandle_t xHandle;
    const char *pcTaskName;
    uint32_t usStackHighWaterMark;
};
inline UBaseType_t uxTaskGetNumberOfTasks() { return mockTasks.size(); }
inline UBaseType_t uxTaskGetSystemState(TaskStatus_t *out, UBaseType_t room, uint32_t *)
{
    if (room < mockTasks.size())
        return 0;
    for (size_t i = 0; i < mockTasks.size(); ++i)
        out[i] = {&mockTasks[i], mockTasks[i].name.c_str(), mockTasks[i].free};
    return mockTasks.size();
}
inline TaskHandle_t xTaskGetHandle(const char *name)
{
    for (MockTask &task : mockTasks)
        if (task.name == name)
            return &task;
    return nullptr;
}
