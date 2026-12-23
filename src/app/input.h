#pragma once

#include "board/profile.h"

// Does nothing on a buoy, which has an LED on the pin of the button.
void serviceInput();

void checkFactoryResetButton(int BootReason);
