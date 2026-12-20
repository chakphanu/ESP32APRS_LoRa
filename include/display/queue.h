#pragma once

#if defined OLED || defined ST7735_160x80
#include <stddef.h>
#include <stdint.h>

void pushRxDisp(const char *line, size_t length);
void pushTxDisp(uint8_t ch, const char *name, char *info);
#endif
