#pragma once

#include <cassert>

using TaskHandle_t = int *;
extern int deleted;
inline void vTaskDelete(TaskHandle_t t) { assert(t); ++deleted; }
