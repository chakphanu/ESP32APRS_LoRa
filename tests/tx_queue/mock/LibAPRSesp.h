#pragma once

#include <stdint.h>
#include <stddef.h>

void APRS_sendTNC2Pkt(uint8_t *data, size_t len);
#ifdef RF2
void APRS_sendTNC2Pkt2(uint8_t *data, size_t len);
bool APRS_rf2TxBusy();
#endif
