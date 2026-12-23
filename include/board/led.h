#pragma once

#include "board/profile.h"

#include <stddef.h>
#include <stdint.h>

// The LEDs of the board, or its pixels: a color with red means transmit, with green receive.
void LED_Status(uint8_t r, uint8_t g, uint8_t b);
// A pixel that announces is white for a moment at the start.
void startStatusLight();
void statusLightStarted();

void flash_morse_text(char *text, size_t len);
