#pragma once

#include "../../../../include/gnss/quality.h"
#include "../../../../include/core/snapshot.h"
#include <Arduino.h>

namespace fw::gnss {
namespace fake {
inline FixQuality current{};
inline fw::data::ReadStatus status = fw::data::ReadStatus::Ok;
inline unsigned snapshots = 0;
} // namespace fake

inline FixQuality fixQuality()
{
    const FixQuality result = fake::current;
    ++fake::snapshots;
    ioPoint("gnss.quality", result.satellites);
    return result;
}

// Same output contract as the producer: untouched unless Ok. The producer
// also returns Empty while qualityValid is false.
inline fw::data::ReadStatus captureFixQuality(FixQuality &out)
{
    const FixQuality result = fake::current;
    const auto status = fake::status;
    ++fake::snapshots;
    ioPoint("gnss.quality", result.satellites);
    if (status == fw::data::ReadStatus::Ok)
        out = result;
    return status;
}
} // namespace fw::gnss
