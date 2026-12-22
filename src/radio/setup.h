#pragma once

#include <cstdint>

// New settings on their way into a radio chip. A setup can take 20 s when the chip
// does not answer, so the task that stores the settings only asks for it and
// taskAPRSPoll does it. Channel 1 or 2. Nothing here waits.
namespace fw::radio {

// Call it under the settings lock, after the last write. The poll keeps its old
// copy of the settings until it does the setup, so the two always fit.
void requestSetup(uint8_t channel);

// True from the request until the result is in APRS_radioStatus().
bool setupPending(uint8_t channel);

// A setup is requested and has not begun, for this or for any radio.
bool setupWaiting(uint8_t channel);
bool setupWaiting();

// For taskAPRSPoll. A request that comes between the two asks for one more setup.
void beginSetup(uint8_t channel);
void endSetup(uint8_t channel);

} // namespace fw::radio
