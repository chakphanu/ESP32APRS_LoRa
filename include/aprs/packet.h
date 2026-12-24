#pragma once

#include <AX25.h>
class String;

namespace fw::aprs {
// Six callsign characters, optional "-15", and an optional used flag per hop.
// This is a text capacity, independent of the TX slot and radio byte limits.
constexpr size_t addressChars = sizeof(AX25Call::call) - 1 + 3;
constexpr size_t tnc2Capacity = 2 * addressChars + 2 +
                                AX25_MAX_RPT * (addressChars + 2) + AX25_MAX_INFO_LEN;
}

// Shorter information of a received packet counts as none.
constexpr size_t shortestHeardInfo = 5;

// Replace the caller's line, or leave it empty on failure.
int packet2Raw(String &line, const AX25Msg &packet, size_t shortestInfo = shortestHeardInfo);
