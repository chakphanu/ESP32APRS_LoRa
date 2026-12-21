#pragma once

#include <stdint.h>

namespace fw::gnss {

struct FixQuality
{
    uint32_t satellites;
    int32_t hdopHundredths;
    double hdop() const { return hdopHundredths / 100.0; }
};

FixQuality fixQuality();

} // namespace fw::gnss
