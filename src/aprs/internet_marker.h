#pragma once

#include <string_view>
#include <strings.h>

namespace fw::aprs {

// Match the entire base call, without the SSID or repeated flag.
// Source and destination checks use only the two TCP markers.
inline bool internetMarker(std::string_view call)
{
    return call.size() == 5 && (!strncasecmp(call.data(), "TCPIP", 5) || !strncasecmp(call.data(), "TCPXX", 5));
}

inline bool internetHop(std::string_view call)
{
    return internetMarker(call) || (call.size() == 3 && !strncasecmp(call.data(), "qA", 2));
}

} // namespace fw::aprs
