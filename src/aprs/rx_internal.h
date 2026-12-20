#pragma once

#include "aprs/rx.h"

bool receiveRxPacket(rxPkgType &packet);
void prepareRxMessage(AX25Msg &msg, const rxPkgType &packet);
