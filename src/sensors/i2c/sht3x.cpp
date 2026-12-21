#include "sht_profile.h"

namespace fw::sensor::sht {

SampleStatus readSht3x(bus::I2cTransaction &tx, Accuracy accuracy, Sample &sample)
{
    // Single shot without clock stretching, for either SHT3x address.
    const Command command = accuracy == Accuracy::High
        ? Command{{0x24, 0x00}, 2, 15} : Command{{0x24, 0x0B}, 2, 6};
    return readPaired(tx, command, 0.0f, 100.0f, sample);
}

} // namespace fw::sensor::sht
