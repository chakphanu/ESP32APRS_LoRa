#pragma once

#include "aprs/packet_type.h"
#include "aprs/telemetry_owner.h"

namespace fw::aprs {

constexpr bool uplinkWanted(uint16_t filter, uint16_t type)
{
    return (filter & FILTER_ENABLE_ALL) || (filter & type);
}

// Check the outer TNC2 header and every wrapped packet before forwarding.
bool acceptTncUplink(const Tnc2Payload &packet);

} // namespace fw::aprs
