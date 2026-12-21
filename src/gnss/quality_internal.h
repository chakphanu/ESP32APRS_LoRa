#pragma once

class TinyGPSPlus;

namespace fw::gnss {

// Call from the GNSS task after encode() completes a valid sentence.
void updateFixQuality(TinyGPSPlus &gps);

} // namespace fw::gnss
