#pragma once

#include <Arduino.h>
#include <KISS.h>

#ifdef BLUETOOTH
// False asks the network task to retry startup later.
bool bluetooth_init();
// Read what the other side has sent: TNC2 lines, KISS frames or an AT command.
void serviceBluetooth();
// Pass a received frame on. pkg is only working space for KISS.
void mirrorToBluetooth(uint8_t (&pkg)[KISS_MAX_PACKET_LEN], const AX25Body &body, const String &tnc2, bool hasTnc2);
#else
inline bool bluetooth_init() { return true; }
inline void serviceBluetooth() {}
inline void mirrorToBluetooth(uint8_t (&)[KISS_MAX_PACKET_LEN], const AX25Body &, const String &, bool) {}
#endif
