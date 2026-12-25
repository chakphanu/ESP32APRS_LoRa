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

// The task of src/web/job.cpp, which only lives while it works.
inline constexpr uint32_t webJobStackBytes = 8192;

// Every other task: those of the framework and the passing ones.
struct SystemStack
{
    char name[16];
    uint16_t free;
};
inline constexpr unsigned systemStackRows = 18;
// Returns the number of rows, none before the first call. Each call asks for a new
// measurement, which serviceMaintenance() makes within 10 s.
unsigned copySystemStacks(SystemStack (&out)[systemStackRows]);
// The size of the stack of such a task, 0 where no constant tells it.
uint32_t systemStackSize(const char *name);
// The sum of the stacks of known size of the tasks that exist now.
uint32_t knownStackBytes();
