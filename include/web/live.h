#pragma once

#include <cstddef>
#include <cstdint>

// What the pages get without asking. Any task may hand it over; the task of the web
// server owns the clients and sends it within half a second.
namespace fw::web {

enum class Live : uint8_t { Packet, Nmea };

// Nothing needs to be formatted while nobody watches.
bool someoneWatches(Live kind);
// Copies the text.
void showLive(Live kind, const char *text, size_t length);

} // namespace fw::web
