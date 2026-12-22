#pragma once

#include <AX25.h>
#include <cstddef>
#include <string_view>

namespace fw::aprs {

// The part of a received packet that goes to APRS-IS. The views borrow the
// information field of the packet.
struct UplinkPacket
{
    // TNC2 header of the innermost third-party packet, empty when not wrapped.
    std::string_view origin;
    std::string_view payload;
};

// The gating rules for RF to APRS-IS. False when the packet must stay on RF.
bool acceptUplink(const AX25Msg &packet, UplinkPacket &out);

// "ORIGIN,qAR,STATION:payload". returnPath selects qAR: the station also
// sends messages back to RF. Zero and an empty text when it does not fit.
size_t formatUplink(const AX25Msg &packet, const UplinkPacket &uplink, const char *station,
                    bool returnPath, char *out, size_t capacity);

} // namespace fw::aprs
