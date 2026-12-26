#pragma once

#include "aprs/packet_type.h"

namespace fw::display {

// History holds flags. A weather object keeps its object badge, a weather
// position gets W, and a third-party wrapper leaves the inner badge alone.
constexpr char packetBadge(uint16_t type)
{
    if (type & FILTER_OBJECT)
        return 'O';
    if (type & FILTER_ITEM)
        return 'I';
    if (type & FILTER_MESSAGE)
        return 'M';
    if (type & FILTER_WX)
        return 'W';
    if (type & FILTER_TELEMETRY)
        return 'T';
    if (type & FILTER_QUERY)
        return 'Q';
    if (type & FILTER_STATUS)
        return 'S';
    return '*';
}

} // namespace fw::display
