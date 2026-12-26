#pragma once

#include <stdint.h>

#define portMAX_DELAY UINT32_MAX
#define pdTRUE true
#define pdMS_TO_TICKS(ms) (ms)

#include <mutex>
using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}
inline void portENTER_CRITICAL(portMUX_TYPE *mux) { mux->lock(); }
inline void portEXIT_CRITICAL(portMUX_TYPE *mux) { mux->unlock(); }
