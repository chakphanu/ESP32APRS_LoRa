#pragma once

#include "aprs/line.h"

// Identity, route and output channels of every role this station sends as.
// Read from the live configuration: use the result at once, never keep it.
namespace fw::aprs {

Route trackerRoute();
Route igateRoute();
Route digiRoute();
Route messageRoute();

// RF_CHANNEL, INET_CHANNEL and RF2_CHANNEL bits.
uint8_t trackerChannels();
uint8_t igateChannels();
uint8_t digiChannels();
uint8_t messageChannels();

} // namespace fw::aprs
