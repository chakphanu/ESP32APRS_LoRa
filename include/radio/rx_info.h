#pragma once

#include <stdint.h>

// RF information captured with a received frame. The rssi/snr/freqErr/rfch
// globals may already belong to a newer packet by the time taskAPRS stores the
// frame, so the values are kept with the frame in the receive queue.
typedef struct rfRxInfoStruct
{
	uint8_t rfch; // 1 = RF1, 2 = RF2
	float rssi;
	float snr;
	float freqErr;
} rfRxInfoType;
