#pragma once
#include "config.h"
#include <radio_settings.h>
#include <atomic>

bool APRS_init(uint8_t channel, const fw::radio::RadioSettings &settings);
bool APRS_txUnderWay(uint8_t channel);
bool APRS_poll();
extern std::atomic<bool> ax25_stateTx;
