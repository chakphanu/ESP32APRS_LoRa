#pragma once

#include "board/profile.h"

#include <stddef.h>
#include <stdint.h>

void LED_Status(uint8_t r, uint8_t g, uint8_t b);

#if FW_IS_BUOY
void flash_morse_text(char *text, size_t len);
#endif
