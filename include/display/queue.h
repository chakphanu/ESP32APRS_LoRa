#pragma once

#include <stddef.h>
#include <stdint.h>

#define TXCH_TCP 0
#define TXCH_RF 1
#define TXCH_DIGI 2
#define TXCH_3PTY 3

typedef struct txDispStruct
{
	uint8_t tx_ch; // TXCH_*
	char name[13]; // "CALLSIGN9-15"
	char info[50];
} txDisp;

#if defined OLED || defined ST7735_160x80
// Queue a received TNC2 line of the given pkgType() if the display filter wants it.
void pushRxDisp(const char *line, size_t length, uint16_t type);
void pushTxDisp(uint8_t ch, const char *name, char *info);
#endif
