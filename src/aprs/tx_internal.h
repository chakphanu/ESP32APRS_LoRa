#pragma once

#include "aprs/tx.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// app/packet_storage.cpp allocates the queue.
extern txQueueType *txQueue;
extern const SemaphoreHandle_t txQueueMutex;
extern DigiHistory digiHistory;
extern uint16_t txLostInSleep; // RTC memory

bool suppressDigi(const AX25Msg &packet, const DigiKey &key);
void pkgTxSend();
