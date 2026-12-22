#pragma once

#include "display/queue.h"

#if defined OLED || defined ST7735_160x80
#include "cppQueue.h"

struct DisplayPacket
{
    char text[300];
    bool toUs = false; // A message to this station.
};

// Defined at the original constructor position in main.cpp.
extern cppQueue queTxDisp;

void initDisplayQueue();
bool hasRxDisplayPacket();
bool peekDisplayPacket(DisplayPacket &packet);
bool receiveDisplayPacket(DisplayPacket &packet);
bool hasTxDisplayPacket();
bool peekTxDisplayPacket(txDisp &packet);
bool receiveTxDisplayPacket(txDisp &packet);
#endif
