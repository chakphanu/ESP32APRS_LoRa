#pragma once

#include <WiFi.h>

// What a modem event asks of the rest of the network.
enum class ModemEvent : uint8_t { None, Connected, ShareStart, ShareStop };

// Runs in the event task.
#ifdef PPPOS
ModemEvent onPppEvent(arduino_event_id_t event, const arduino_event_info_t &info);
#else
inline ModemEvent onPppEvent(arduino_event_id_t, const arduino_event_info_t &) { return ModemEvent::None; }
#endif
