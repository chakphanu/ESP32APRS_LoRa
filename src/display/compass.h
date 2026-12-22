#pragma once

#include "display/present.h"

#if FW_HAS_DISPLAY
void line_angle(signed int startx, signed int starty, unsigned int length, unsigned int angle, unsigned int color);
void compass_label(signed int startx, signed int starty, unsigned int length, double angle, unsigned int color);
void compass_arrow(signed int startx, signed int starty, unsigned int length, double angle, unsigned int color);
#endif
