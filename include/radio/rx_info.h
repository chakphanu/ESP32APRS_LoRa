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
	uint32_t airtimeMs = 0; // On air, worked out for LoRa. 0 = unknown.
	uint8_t codingRate = 0; // 5 to 8 for 4/5 to 4/8, of the header. 0 = unknown.
	bool lora = false; // The modem at reception. Only LoRa supplies SNR and frequency error.
} rfRxInfoType;
