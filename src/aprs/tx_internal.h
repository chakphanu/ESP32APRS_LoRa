#pragma once

#include "aprs/tx.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Preserve constructor order and queue allocation in main.cpp.
extern txQueueType *txQueue;
extern const SemaphoreHandle_t txQueueMutex;
extern DigiHistory digiHistory;
extern uint16_t txLostInSleep; // RTC memory

bool suppressDigi(const AX25Msg &packet, const DigiKey &key);
void pkgTxSend();
