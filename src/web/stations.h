#pragma once

#include "aprs/history.h"
#include "aprs/packet.h"
#include "pbuf.h"

namespace fw::web {

// Reference position for distances and bearings.
struct StationView
{
    bool based = false; // the position of this device is known
    double latitude = 0, longitude = 0;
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
    bool loadDetail(int row);
    bool parsed = false;
    bool hasTelemetry = false, hasSignal = false;
};

// Room for one row of the list.
constexpr size_t stationCapacity = 768;
// Room for the signal statistics.
constexpr size_t signalCapacity = 256;
// Room for the packet, its longest text and the names around it, every byte escaped.
constexpr size_t stationDetailCapacity = 2048 + 6 * (aprs::tnc2Capacity + sizeof(AprsPacket::data)) + signalCapacity;

// One JSON object each. They return its length, or 0 when there is nothing to show.
size_t writeStation(StationWork &work, int row, const StationView &view, char *out, size_t capacity);
// Call loadDetail once before measuring or writing the result.
size_t writeStationDetail(const StationWork &work, const StationView &view, char *out, size_t capacity);

} // namespace fw::web
