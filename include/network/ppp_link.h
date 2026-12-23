#pragma once

#include "network/ppp.h"

// The state of the modem link for code that reads as one path.
#ifdef PPPOS
#include <PPP.h>

namespace fw::network {
inline bool pppConnected() { return PPP.connected(); }
inline int pppRssi() { return pppStatus.rssi; }
} // namespace fw::network
#else
namespace fw::network {
inline bool pppConnected() { return false; }
inline int pppRssi() { return -127; } // Unknown.
} // namespace fw::network
#endif
