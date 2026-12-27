#pragma once

class TinyGPSPlus;

namespace fw::gnss {

// The GNSS task withdraws the previous source before it resets the parser.
void invalidatePosition();

// Call from the GNSS task after encode() completes a valid sentence.
void updatePosition(TinyGPSPlus &gps);

// Call from every GNSS task loop pass, with or without input. Republishes only
// when a validity bit has aged out (or a failed publish left the snapshot
// behind the parser), so a receiver that went silent still loses its fix.
void refreshPositionAge(TinyGPSPlus &gps);

} // namespace fw::gnss
