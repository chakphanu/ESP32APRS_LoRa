#pragma once

#include "board/profile.h"
#include <stdint.h>

// The knob that turns the pages of the display. A board without one has empty functions.
#if FW_HAS_ENCODER
void startEncoder();
void setEncoderPage(uint8_t page);
// Shows the page that the knob has been turned to.
void serviceEncoder();
#else
inline void startEncoder() {}
inline void setEncoderPage(uint8_t) {}
inline void serviceEncoder() {}
#endif
