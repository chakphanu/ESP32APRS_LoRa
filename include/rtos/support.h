#pragma once

#include <freertos/FreeRTOS.h>

namespace fw::rtos {

// The FreeRTOS of this build has static mutexes. A driver that needs one refuses to start without.
inline constexpr bool staticMutex = configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION;

} // namespace fw::rtos
