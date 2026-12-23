#pragma once

#include "board/profile.h"
#include <stdint.h>

// The knob that turns the pages of the display. encoder.cpp has what runs where there is one.
void attachEncoder();
void placeEncoder(uint8_t page);
void showEncoderPage();

// On a board without one these are nothing.
inline void startEncoder()
{
    if constexpr (fw::board::hasEncoder)
        attachEncoder();
}
inline void setEncoderPage(uint8_t page)
{
    if constexpr (fw::board::hasEncoder)
        placeEncoder(page);
}
// Shows the page that the knob has been turned to.
inline void serviceEncoder()
{
    if constexpr (fw::board::hasEncoder)
        showEncoderPage();
}
