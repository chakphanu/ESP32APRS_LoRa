#pragma once

#include "board/profile.h"

#if FW_HAS_ENCODER
extern int encoder0Pos;
extern int encoder0PosPrev;
#endif

#ifndef BUOY
void serviceInput();
#endif

void checkFactoryResetButton(int BootReason);
