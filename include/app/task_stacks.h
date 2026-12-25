#pragma once

#include <cstdint>

// The stacks as serviceMaintenance() last measured them. Another task must not ask
// FreeRTOS itself: a task can end while its handle is read.
struct TaskStack
{
    const char *name;
    uint32_t free; // In byte, at the worst moment since the start of the task.
    uint32_t size; // 0: not measured, or the task does not run.
};
inline constexpr unsigned taskStackCount = 7;
TaskStack taskStack(unsigned index);
