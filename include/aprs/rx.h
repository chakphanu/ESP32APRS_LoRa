#pragma once

#include <AX25.h>
#include "radio/rx_info.h"

typedef struct rxPkgStruct
{
	AX25Body body;
	rfRxInfoType rf;
} rxPkgType;

void initRxQueue();
void aprs_rf_callback(const AX25FrameView &frame);
void aprs_msg_callback(const AX25FrameView &frame);
