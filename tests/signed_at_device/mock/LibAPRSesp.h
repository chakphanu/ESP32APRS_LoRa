#pragma once
#include "config.h"
#include "../../../lib/LibAPRS_LoRa/radio_status.h"
bool APRS_init(Configuration *);
bool APRS_init2(Configuration *);
bool APRS_txUnderWay(uint8_t channel);
