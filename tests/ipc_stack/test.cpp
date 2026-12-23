#include <freertos/task.h>
#include <cassert>
#include <initializer_list>

extern "C" BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t, const char *, uint32_t,
                                                     void *, UBaseType_t, TaskHandle_t *,
                                                     BaseType_t);

namespace
{
struct Call
{
    TaskFunction_t task;
    const char *name;
    uint32_t stack;
    void *arg;
    UBaseType_t priority;
    TaskHandle_t *handle;
    BaseType_t core;
} last;

void body(void *) {}

uint32_t created(const char *name, uint32_t stack)
{
    int arg = 0;
    TaskHandle_t handle = nullptr;
    assert(__wrap_xTaskCreatePinnedToCore(body, name, stack, &arg, 24, &handle, 1) == 7);
    assert(last.task == body && last.name == name && last.arg == &arg);
    assert(last.priority == 24 && last.handle == &handle && last.core == 1);
    return last.stack;
}
}

extern "C" BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t task, const char *name,
                                                     uint32_t stack, void *arg,
                                                     UBaseType_t priority, TaskHandle_t *handle,
                                                     BaseType_t core)
{
    last = {task, name, stack, arg, priority, handle, core};
    return 7;
}

int main()
{
#if CONFIG_FREERTOS_UNICORE
    assert(created("ipc0", 1024) == 1024);
#else
    assert(created("ipc0", 1024) == 2048);
    assert(created("ipc1", 1024) == 2048);
#endif
    assert(created("ipc1", 4096) == 4096);
    for (const char *name : {"ipc", "ipc2", "ipc10", "ipcx", "taskAPRS", ""})
        assert(created(name, 1024) == 1024);
    assert(created(nullptr, 1024) == 1024);
}
