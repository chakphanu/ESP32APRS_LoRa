#pragma once
#include "FreeRTOS.h"
#include <cstring>
#include <string>
#include <vector>

struct MockTask
{
    std::string name;
    uint32_t free;
    UBaseType_t number = 1;
};
inline std::vector<MockTask> mockTasks;
inline void (*afterSnapshot)() = nullptr;

using TaskHandle_t = MockTask *;
struct TaskStatus_t
{
    TaskHandle_t xHandle;
    const char *pcTaskName;
    UBaseType_t xTaskNumber;
    uint32_t usStackHighWaterMark;
};
inline UBaseType_t uxTaskGetNumberOfTasks() { return mockTasks.size(); }
inline UBaseType_t uxTaskGetSystemState(TaskStatus_t *out, UBaseType_t room, uint32_t *)
{
    if (room < mockTasks.size())
        return 0;
    const UBaseType_t count = mockTasks.size();
    // Even a task in the snapshot may no longer have readable name storage.
    for (size_t i = 0; i < count; ++i)
        out[i] = {&mockTasks[i], nullptr, mockTasks[i].number, mockTasks[i].free};
    if (afterSnapshot)
        afterSnapshot();
    return count;
}
inline TaskHandle_t xTaskGetHandle(const char *name)
{
    for (MockTask &task : mockTasks)
        if (task.name == name)
            return &task;
    return nullptr;
}
