#pragma once
#include <cstdint>
#include <mutex>
using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(mux) (mux)->lock()
#define portEXIT_CRITICAL(mux) (mux)->unlock()
#define configMINIMAL_STACK_SIZE 1536
#define configTIMER_TASK_STACK_DEPTH 3120
using UBaseType_t = unsigned;
