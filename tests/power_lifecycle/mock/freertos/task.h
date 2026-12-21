#pragma once
struct Worker;
using TaskHandle_t = Worker *;
enum eTaskState { eRunning, eReady, eBlocked, eSuspended, eDeleted };
eTaskState eTaskGetState(TaskHandle_t handle);
int xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, int stack,
                           void *arg, int priority, TaskHandle_t *out, int core);
void vTaskDelete(TaskHandle_t handle);
void vTaskSuspend(TaskHandle_t handle);
void vTaskResume(TaskHandle_t handle);
void vTaskDelay(unsigned long ticks);
