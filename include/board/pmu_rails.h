#pragma once

#include <stdint.h>

// The rails of the AXP2101 that feed something on this board. Its DC1 feeds the ESP32 and
// is not among them. A board without this chip has none, and every call succeeds.
namespace fw::board {

struct KeptRails
{
    bool radio, gnss;
};

// For setupPower(), which holds the lease of the PMU.
void setUpPmuRails();
// Off for a sleep. The first failure ends it, but with toTheEnd every rail gets its
// attempt: for a sleep that cannot be called off any more. Does not wait for the bus.
bool cutPmuRails(KeptRails kept, bool toTheEnd);
// Goes on at the rail nextRail. The caller sets it to 0 before each new restore.
bool restorePmuRails(uint8_t &nextRail);

} // namespace fw::board
