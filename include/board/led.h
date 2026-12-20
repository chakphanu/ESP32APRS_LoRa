#pragma once

#include <stddef.h>
#include <stdint.h>

void LED_Status(uint8_t r, uint8_t g, uint8_t b);

#ifdef BUOY
void flash_morse_text(char *text, size_t len);
#endif
