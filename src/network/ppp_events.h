#pragma once

#include <WiFi.h>

// Runs in the event task. True when the VPN has to be set up over the modem.
#ifdef PPPOS
bool onPppEvent(arduino_event_id_t event, const arduino_event_info_t &info);
#else
inline bool onPppEvent(arduino_event_id_t, const arduino_event_info_t &) { return false; }
#endif
