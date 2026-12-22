#pragma once

#include <stdint.h>

namespace fw::radio {

// The settings of one radio. LibAPRS keeps one copy per radio, taken as a whole by
// APRS_init/APRS_init2 and by the poll after a completed settings edit that leaves
// the radios alone. A setup that the poll repeats by itself uses this copy: the live
// configuration can be in the middle of a change.
// Writers hold radioMutex and fifoMutex; readers hold either one.
struct RadioSettings {
    bool enabled = false;
    uint8_t type = 0;
    uint8_t mode = 0;
    bool ax25 = false;
    bool cad = false;
    int8_t dio1 = -1;
    float lnaExtDb = 0;
    bool rxBoost = false;
    float bandwidthKhz = 0;

    // Only for the setup of the driver. Both radios share the bus pins of RF1.
    int8_t sclk = -1, miso = -1, mosi = -1;
    int8_t nss = -1, dio0 = -1, reset = -1, rxEn = -1, txEn = -1;
    float freq = 0;
    int32_t freqOffset = 0;
    float br = 0;
    uint8_t sf = 0, cr = 0, sync = 0;
    int8_t power = 0;
    uint8_t preamble = 0, shaping = 0, encoding = 0;
};

} // namespace fw::radio
