#pragma once

#include <stdint.h>

namespace fw::gnss {

struct FixQuality
{
    uint32_t satellites;
    int32_t hdopHundredths;
    double hdop() const { return hdopHundredths / 100.0; }
};

// Convenience projection with the bounded consumer wait. Returns {0, 0}
// (no satellites, HDOP unknown) when the position is Busy or Empty or its
// SAT/HDOP is not a current reading (qualityValid false), the same
// value TinyGPS++ reports before its first commit. It never waits without a
// bound and never returns a value from a rejected read. Callers that must
// distinguish "busy" from "no fix" use captureFixQuality in position/gnss.h.
FixQuality fixQuality();

} // namespace fw::gnss
