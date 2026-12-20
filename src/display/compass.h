#pragma once

#if defined OLED || defined ST7735_160x80
void line_angle(signed int startx, signed int starty, unsigned int length, unsigned int angle, unsigned int color);
void compass_label(signed int startx, signed int starty, unsigned int length, double angle, unsigned int color);
void compass_arrow(signed int startx, signed int starty, unsigned int length, double angle, unsigned int color);
#endif
