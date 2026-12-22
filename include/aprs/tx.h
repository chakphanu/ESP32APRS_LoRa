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
	bool heard; // Received on RF, on its way to APRS-IS.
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
// A packet from RF for APRS-IS. It waits for a login that is not finished, but only 25 s, and
// takes no more than half of the queue meanwhile. The queue counts what became of it.
bool pkgTxPushHeard(const char *info, size_t len);
bool txIdle();
// Mode C clears the queue and the statistics. The first call, right before it sleeps, keeps the
// number of packets that still wait, and the second adds it to the dropped ones of the next start.
void keepLostInSleep();
void countLostInSleep();
void aprs_tx_callback(bool success);
