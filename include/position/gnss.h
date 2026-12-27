#pragma once

#include "position/data.h"

namespace fw::gnss {

// Bounded lock wait for consumers that act on the position. The producer holds
// the lock only to copy one PositionData. Two ticks is the smallest wait that
// guarantees at least one full tick, because a one-tick wait may expire at the
// next tick boundary immediately. Busy after this wait means "defer", never
// "use the previous value". Never wait without a bound here.
inline constexpr uint32_t kPositionReadWaitTicks = 2;

// Oldest receiver commit the producer still publishes as current. TinyGPS++
// keeps isValid() true forever after the first commit, so without an age a
// lost fix stays "valid". Receivers report at 1 Hz by default, so 10 s is ten
// missed epochs: short dropouts (bridges, a parked car) keep the fix, while
// the tracker (SmartBeacon minimum 5 s, maximum 30 s by default) stops using a
// stale fix after at most two minimum intervals. Applies to location, altitude,
// SAT/HDOP and speed/course. Date and time keep their own TinyGPS++ validity.
inline constexpr uint32_t kFixMaxAgeMs = 10000;

bool initializePositions();

// Reads recheck each group's commit time after copying the snapshot. Validity
// may expire without a revision change while the producer is blocked.
// Try once without waiting, for render paths that can skip a frame.
// On Busy or Empty `out` is left untouched.
fw::data::ReadStatus copyLatest(fw::position::PositionSnapshot &out);

// Wait at most kPositionReadWaitTicks. On Busy or Empty `out` is left
// untouched and the caller must defer the decision that needed it.
fw::data::ReadStatus capturePosition(fw::position::PositionSnapshot &out);

// SAT and HDOP from one publication with the same wait and output contract.
// A publication without qualityValid (no GGA yet, or aged out) reads as Empty.
fw::data::ReadStatus captureFixQuality(FixQuality &out);

} // namespace fw::gnss
