#pragma once

#include <stdint.h>

class TinyGPSPlus;

namespace fw::gnss {

// The GNSS task withdraws the previous source before it resets the parser.
void invalidatePosition();

// Nonempty NMEA terms 0..9 from the current sentence. Direct callers
// feeding fully populated parser fixtures can omit this metadata.
struct SentenceTerms
{
    uint16_t nonempty = 0x3ff;
    bool rmc = false;

    bool has(unsigned term) const { return (nonempty & (1u << term)) != 0; }
};

// Call from the GNSS task after encode() completes a valid sentence.
void updatePosition(TinyGPSPlus &gps, SentenceTerms terms = {});

// Call from every GNSS task loop pass, with or without input. Republishes only
// when a validity bit has aged out (or a failed publish left the snapshot
// behind the parser), so a receiver that went silent still loses its fix.
void refreshPositionAge(TinyGPSPlus &gps);

} // namespace fw::gnss
