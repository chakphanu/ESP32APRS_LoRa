#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct txDispStruct
{
	uint8_t tx_ch;
	char name[13]; // "CALLSIGN9-15"
	char info[50];
} txDisp;

#if defined OLED || defined ST7735_160x80
void pushRxDisp(const char *line, size_t length);
void pushTxDisp(uint8_t ch, const char *name, char *info);
#endif
