#pragma once

#include <stdint.h>

extern unsigned long iGatetickInterval;
extern char EVENT_TX_POSITION;
extern unsigned char SB_SPEED, SB_SPEED_OLD;
extern int16_t SB_HEADING;
extern uint16_t tx_interval;
extern unsigned int tx_counter;
extern int16_t last_heading;

void smartbeacon(void);
