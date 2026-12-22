#pragma once

#include <AX25.h>
#include <cstddef>
#include <cstdint>

namespace fw::aprs {

// taskAPRS, for every packet that a radio of this device has received.
void noteHeard(const AX25Msg &packet);

// taskNetwork, for a line from APRS-IS after everybody else has read it: the line becomes a
// third-party packet for RF. False if it stays off RF; the counters of the rules tell why.
bool sendDownlink(char (&line)[300], size_t length, uint16_t type);

} // namespace fw::aprs
