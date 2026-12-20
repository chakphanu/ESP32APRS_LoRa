#pragma once

#include "digi_history.h"

#ifdef BOARD_HAS_PSRAM
#define PKGTXSIZE 10
#else
#define PKGTXSIZE 5
#endif

typedef struct txQueue_struct
{
	uint8_t Channel; // Pending destinations. Zero means the slot is free.
	DigiKey digi;
	uint32_t timeStamp;
	uint32_t Delay;
	size_t length;
	char Info[300];
} txQueueType;

#define RF_CHANNEL (1 << 0)
#define INET_CHANNEL (1 << 1)
#define RF2_CHANNEL (1 << 2)

bool pkgTxPush(const char *info, size_t len, int dly, uint8_t Ch, const DigiKey *digi = nullptr);
bool txIdle();
void aprs_tx_callback(bool success);
