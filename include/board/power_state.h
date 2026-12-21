#pragma once

#include <stdint.h>
#include <atomic>

// Radio readiness and standby state maintained by the application.
extern uint8_t Sleep_Activate;
extern bool AFSKInitAct;
extern std::atomic<uint32_t> timeSleep;

// Retained state defined in main.cpp.
extern bool pwr_status;
extern float VBat;
extern float TempNTC;
extern bool VBat_Flag;

// This flag is ordinary RAM and is reset on boot.
extern bool VbatRead;
