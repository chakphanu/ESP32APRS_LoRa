#pragma once

#include <AX25.h>
#include <cstddef>
#include <cstdint>

namespace fw::aprs {

// taskAPRS, for every packet that a radio of this device has received. radio: 1 or 2, as in
// rfRxInfoType. Only the radio that the lines from APRS-IS go out on counts.
void noteHeard(const AX25Msg &packet, uint8_t radio);

// taskNetwork, for a line from APRS-IS after everybody else has read it: the line becomes a
// third-party packet for RF. False if it stays off RF; the counters of the rules tell why.
bool sendDownlink(char (&line)[300], size_t length, uint16_t type);

} // namespace fw::aprs
