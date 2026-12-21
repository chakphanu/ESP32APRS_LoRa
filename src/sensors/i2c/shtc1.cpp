#include "sht_profile.h"

namespace fw::sensor::sht {

SampleStatus readShtc1(bus::I2cTransaction &tx, Sample &sample)
{
    // Temperature-first measurement without clock stretching.
    return readPaired(tx, {{0x78, 0x66}, 2, 15}, 0.0f, 100.0f, sample);
}

} // namespace fw::sensor::sht
