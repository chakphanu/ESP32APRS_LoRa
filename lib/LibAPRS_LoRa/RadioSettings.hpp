#pragma once

#include <stdint.h>

namespace fw::radio {

// The fields of one radio slot that the poll, receive and transmit paths use.
// LibAPRS keeps one copy per radio, refreshed from the live configuration by
// the poll after each completed settings edit and by APRS_init/APRS_init2.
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
};

} // namespace fw::radio
