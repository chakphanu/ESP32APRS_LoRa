#pragma once
#include "config.h"
#include "../../../lib/LibAPRS_LoRa/radio_settings.h"
#include "../../../lib/LibAPRS_LoRa/radio_status.h"
bool APRS_init(uint8_t channel, const fw::radio::RadioSettings &settings);
bool APRS_txUnderWay(uint8_t channel);
