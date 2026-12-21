#pragma once

#include "../../../../include/gnss/quality.h"
#include <Arduino.h>

namespace fw::gnss {
namespace fake {
inline FixQuality current{};
inline unsigned snapshots = 0;
} // namespace fake

inline FixQuality fixQuality()
{
    const FixQuality result = fake::current;
    ++fake::snapshots;
    ioPoint("gnss.quality", result.satellites);
    return result;
}
} // namespace fw::gnss
