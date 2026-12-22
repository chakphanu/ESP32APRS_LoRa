#pragma once

#include "board/profile.h"

#if FW_IS_BUOY // It has an LED on the pin of the button.
inline void serviceInput() {}
#else
void serviceInput();
#endif

void checkFactoryResetButton(int BootReason);
