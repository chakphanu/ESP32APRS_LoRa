#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// True once after each copySystemStacks(), so while somebody looks at the page Memory.
bool systemStacksWanted();
// The tasks in `ours` have rows of their own. FreeRTOS walks over every stack with the
// interrupts off, so only when wanted.
void measureSystemStacks(const TaskHandle_t *ours, unsigned count);
// Of knownStackBytes(): the tasks that are not ours.
uint32_t existingSystemStackBytes();
