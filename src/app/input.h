#pragma once

#ifdef BUOY // It has an LED on the pin of the button.
inline void serviceInput() {}
#else
void serviceInput();
#endif

void checkFactoryResetButton(int BootReason);
