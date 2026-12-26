#pragma once

#include "aprs/history.h"
#include "aprs/packet.h"
#include "pbuf.h"

namespace fw::web {

// What the distances and the radio values of the rows refer to.
struct StationView
{
    bool based = false; // the position of this device is known
    double latitude = 0, longitude = 0;
    bool lora[2] = {}; // only LoRa measures the SNR and the frequency error
};

// Scratch for one row of the heard stations. The parser changes frame.data, so raw
// keeps the packet as it came. Too large for the stack of a task.
struct StationWork
{
    pbuf_t frame;
    pkgListType packet;
    TelemetryType telemetry;
    aprs::HeardSignal signal;
    char raw[aprs::tnc2Capacity + 1];
    char source[12], destination[12], path[160];

    // False when the row is empty. The packet may still be one that does not parse.
    bool load(int row);
    bool parsed = false;
};

// Room for one row of the list.
constexpr size_t stationCapacity = 768;
// Room for the signal statistics, and for one sample of them.
constexpr size_t signalCapacity = 256 + 32 * aprs::HeardSignal::ringSize;
// Room for the packet, its longest text and the names around it, every byte escaped.
constexpr size_t stationDetailCapacity = 2048 + 6 * (aprs::tnc2Capacity + sizeof(AprsPacket::data)) + signalCapacity;

// One JSON object each. They return its length, or 0 when there is nothing to show.
size_t writeStation(StationWork &work, int row, const StationView &view, char *out, size_t capacity);
size_t writeStationDetail(StationWork &work, int row, const StationView &view, char *out, size_t capacity);

} // namespace fw::web
