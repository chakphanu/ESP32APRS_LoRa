#include "sht_profile.h"

namespace fw::sensor::sht {

SampleStatus readSht4x(bus::I2cTransaction &tx, Accuracy accuracy, Sample &sample)
{
    const Command command = accuracy == Accuracy::High
        ? Command{{0xFD, 0}, 1, 10} : Command{{0xF6, 0}, 1, 4};
    return readPaired(tx, command, -6.0f, 125.0f, sample);
}

} // namespace fw::sensor::sht
