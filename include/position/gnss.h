#pragma once

#include "position/data.h"

namespace fw::gnss {

// Bounded lock wait for consumers that act on the position. The producer holds
// the lock only to copy one PositionData. Two ticks is the smallest wait that
// guarantees at least one full tick, because a one-tick wait may expire at the
// next tick boundary immediately. Busy after this wait means "defer", never
// "use the previous value". Never wait without a bound here.
inline constexpr uint32_t kPositionReadWaitTicks = 2;

bool initializePositions();

// Try once without waiting, for render paths that can skip a frame.
// On Busy or Empty `out` is left untouched.
fw::data::ReadStatus copyLatest(fw::position::PositionSnapshot &out);

// Wait at most kPositionReadWaitTicks. On Busy or Empty `out` is left
// untouched and the caller must defer the decision that needed it.
fw::data::ReadStatus capturePosition(fw::position::PositionSnapshot &out);

// SAT and HDOP from one publication with the same wait and output contract.
fw::data::ReadStatus captureFixQuality(FixQuality &out);

} // namespace fw::gnss
