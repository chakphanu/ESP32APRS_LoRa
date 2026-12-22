#pragma once

#include "display/queue.h"
#include "display/present.h"

#if FW_HAS_DISPLAY
struct DisplayPacket
{
    char text[300];
    bool toUs = false; // A message to this station.
};

// The oldest one with its ticket for remove, or 0. It may be gone by then, for a newer one.
uint32_t peekDisplayPacket(DisplayPacket &packet);
void removeDisplayPacket(uint32_t ticket);
uint32_t peekTxDisplayPacket(txDisp &packet);
void removeTxDisplayPacket(uint32_t ticket);
// All that wait, but not the messages to this station.
void dropDisplayPackets();
#endif
