#pragma once
#include <stdint.h>

#if CONFIG_FREERTOS_UNICORE
#define portNUM_PROCESSORS 1
#else
#define portNUM_PROCESSORS 2
#endif

int xPortGetCoreID();
