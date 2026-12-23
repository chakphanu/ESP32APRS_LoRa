#pragma once

#include <stdint.h>
#include <atomic>

// Radio readiness and standby state maintained by the application.
extern uint8_t Sleep_Activate;
extern bool AFSKInitAct;
extern std::atomic<uint32_t> timeSleep;

// Retained state, in board/retained.cpp.
extern bool pwr_status;
