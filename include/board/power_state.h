#pragma once

#include <stdint.h>

// Radio readiness and standby state maintained by the application.
extern uint8_t Sleep_Activate;
extern unsigned long StandByTick;
extern bool AFSKInitAct;
extern bool save_mode;
extern bool save_act;
extern long timeSleep;

// Retained state defined in main.cpp.
extern bool pwr_status;
extern float VBat;
extern float TempNTC;
extern bool VBat_Flag;

// This flag is ordinary RAM and is reset on boot.
extern bool VbatRead;
