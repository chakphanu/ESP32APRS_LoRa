#pragma once

#include "board/profile.h"
#include <stdint.h>

// The knob that turns the pages of the display. On a board without one they do nothing.
void startEncoder();
void setEncoderPage(uint8_t page);
// Shows the page that the knob has been turned to.
void serviceEncoder();
