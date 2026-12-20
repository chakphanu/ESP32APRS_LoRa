#pragma once

#ifdef APRS_LORA_HT
extern int encoder0Pos;
extern int encoder0PosPrev;
#endif

#ifndef BUOY
void serviceInput();
#endif

void checkFactoryResetButton(int BootReason);
