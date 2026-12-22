#pragma once

#include <stdint.h>
#include <stddef.h>

#include "RadioStatus.hpp"

void APRS_sendTNC2Pkt(uint8_t *data, size_t len, uint32_t queuedMs);
fw::radio::RadioStatus APRS_radioStatus(uint8_t channel);
bool APRS_txUnderWay(uint8_t channel);
bool APRS_radioResting();
#ifdef RF2
void APRS_sendTNC2Pkt2(uint8_t *data, size_t len, uint32_t queuedMs);
bool APRS_rf2TxBusy();
#endif
