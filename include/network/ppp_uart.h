#pragma once

#include "bus/uart.h"

// The UART that the modem stack takes for itself, as the bus sees it.
namespace fw::network {
#ifdef PPPOS
fw::bus::ExternalUart modemClaim(); // From the settings.
#else
inline fw::bus::ExternalUart modemClaim() { return {}; }
#endif
} // namespace fw::network
