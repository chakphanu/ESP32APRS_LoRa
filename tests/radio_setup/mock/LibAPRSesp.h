#pragma once
#include "config.h"
#include <atomic>

bool APRS_init(Configuration *cfg);
bool APRS_init2(Configuration *cfg);
bool APRS_txUnderWay(uint8_t channel);
bool APRS_poll();
extern std::atomic<bool> ax25_stateTx;
