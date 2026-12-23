// The prebuilt libraries of Arduino 3.1.3 give the IDF IPC tasks 1024 bytes each
// (CONFIG_ESP_IPC_TASK_STACK_SIZE), and sdkconfig cannot change that here.
// Calls such as gpio_install_isr_service(), which the first attachInterrupt()
// makes, run esp_intr_alloc() and its heap allocation on such a task. With an
// interrupt on top this passes the end of the stack. tools/ipc_stack.py links
// esp_ipc_init() to this wrapper, so the tasks keep their core and priority and
// only get a larger stack.
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern "C" BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t, const char *, uint32_t,
                                                     void *, UBaseType_t, TaskHandle_t *,
                                                     BaseType_t);

namespace
{
[[maybe_unused]] constexpr uint32_t ipcStackBytes = 2048;

[[maybe_unused]] bool ipcTask(const char *name)
{
    return name && name[0] == 'i' && name[1] == 'p' && name[2] == 'c' &&
           (name[3] == '0' || name[3] == '1') && !name[4];
}
}

extern "C" BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t task, const char *name,
                                                     uint32_t stack, void *arg,
                                                     UBaseType_t priority, TaskHandle_t *handle,
                                                     BaseType_t core)
{
#if !defined(CONFIG_FREERTOS_UNICORE) || !CONFIG_FREERTOS_UNICORE
    // A single core target does not run these calls on an IPC task.
    if (stack < ipcStackBytes && ipcTask(name))
        stack = ipcStackBytes;
#endif
    return __real_xTaskCreatePinnedToCore(task, name, stack, arg, priority, handle, core);
}
