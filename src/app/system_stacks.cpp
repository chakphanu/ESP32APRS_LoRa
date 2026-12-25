#include "system_stacks.h"

#include "app/task_stacks.h"
#include "board/ipc_stack.h"
#include <atomic>
#include <cstring>
#include <esp_task.h>
#include <memory>
#include <new>

namespace {

#if defined(CONFIG_FREERTOS_UNICORE) && CONFIG_FREERTOS_UNICORE
constexpr uint32_t ipcBytes = CONFIG_ESP_IPC_TASK_STACK_SIZE;
#else
constexpr uint32_t ipcBytes = CONFIG_ESP_IPC_TASK_STACK_SIZE < ipcStackBytes ? ipcStackBytes : CONFIG_ESP_IPC_TASK_STACK_SIZE;
#endif

// Only where a constant of the build or the source of the maker of the task tells the size.
struct Known
{
    const char *name;
    uint32_t size;
};
constexpr Known known[] = {
    {"IDLE", configMINIMAL_STACK_SIZE},
    {"IDLE0", configMINIMAL_STACK_SIZE},
    {"IDLE1", configMINIMAL_STACK_SIZE},
    {"ipc0", ipcBytes},
    {"ipc1", ipcBytes},
    {"Tmr Svc", configTIMER_TASK_STACK_DEPTH},
    {"esp_timer", ESP_TASK_TIMER_STACK},
    {"sys_evt", ESP_TASKD_EVENT_STACK},
    {"tiT", ESP_TASK_TCPIP_STACK},
    {"arduino_events", 4096}, // The default of NetworkEvents.cpp of the framework.
    {"async_tcp", CONFIG_ASYNC_TCP_STACK_SIZE},
    {"web_job", webJobStackBytes},
};

SystemStack stacks[systemStackRows];
unsigned stackCount;
std::atomic<bool> wanted{false};
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

} // namespace

uint32_t systemStackSize(const char *name)
{
    for (const Known &task : known)
        if (!std::strcmp(task.name, name))
            return task.size;
    return 0;
}

uint32_t existingSystemStackBytes()
{
    uint32_t sum = 0;
    for (const Known &task : known)
        if (xTaskGetHandle(task.name))
            sum += task.size;
    return sum;
}

bool systemStacksWanted() { return wanted.exchange(false); }

void measureSystemStacks(const TaskHandle_t *ours, unsigned count)
{
    // Room for tasks that start between the two calls, or the second returns nothing.
    const UBaseType_t room = uxTaskGetNumberOfTasks() + 4;
    const std::unique_ptr<TaskStatus_t[]> tasks(new (std::nothrow) TaskStatus_t[room]);
    if (!tasks)
        return;
    const UBaseType_t found = uxTaskGetSystemState(tasks.get(), room, nullptr);
    SystemStack next[systemStackRows]{};
    unsigned rows = 0;
    for (UBaseType_t i = 0; i < found && rows < systemStackRows; ++i)
    {
        bool own = false;
        for (unsigned j = 0; j < count; ++j)
            own = own || tasks[i].xHandle == ours[j];
        if (own)
            continue;
        std::strncpy(next[rows].name, tasks[i].pcTaskName, sizeof(next[rows].name) - 1);
        const uint32_t free = tasks[i].usStackHighWaterMark; // In byte, as ESP-IDF counts stacks.
        next[rows++].free = free < UINT16_MAX ? free : UINT16_MAX;
    }
    portENTER_CRITICAL(&mux);
    std::memcpy(stacks, next, sizeof(stacks));
    stackCount = rows;
    portEXIT_CRITICAL(&mux);
}

unsigned copySystemStacks(SystemStack (&out)[systemStackRows])
{
    wanted = true;
    portENTER_CRITICAL(&mux);
    std::memcpy(out, stacks, sizeof(stacks));
    const unsigned rows = stackCount;
    portEXIT_CRITICAL(&mux);
    return rows;
}
