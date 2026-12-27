#pragma once

#include <cstring>

namespace fw::aprs {

// The body starts at the nine-byte addressee, after the message data type.
inline bool isTelemetryMessage(const char *body, size_t length) noexcept
{
    return length >= 15 && body[9] == ':' && body[14] == '.' &&
           (std::memcmp(body + 10, "PARM", 4) == 0 ||
            std::memcmp(body + 10, "UNIT", 4) == 0 ||
            std::memcmp(body + 10, "EQNS", 4) == 0 ||
            std::memcmp(body + 10, "BITS", 4) == 0) &&
           !std::memchr(body, 0, 9);
}

} // namespace fw::aprs
