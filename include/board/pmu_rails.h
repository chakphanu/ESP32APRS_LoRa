#pragma once

#include <stdint.h>

// The rails of the AXP2101 that feed something on this board. Its DC1 feeds the ESP32 and
// is not among them. A board without this chip has none, and every call succeeds.
namespace fw::board {

struct KeptRails
{
    bool radio, gnss;
};

// For setupPower(), which holds the lease of the PMU. A rail whose voltage the PMU does not
// take is not switched on.
void setUpPmuRails();
// The outputs that feed nothing on this board. The same holds for the lease.
void cutUnusedPmuRails();
// Off for a sleep. The first failure ends it, but before a deep sleep, which cannot be
// called off any more, every rail gets its attempt. Does not wait for the bus.
bool cutPmuRails(KeptRails kept, bool deepSleep);
// Goes on at the rail nextRail. The caller sets it to 0 before each new restore. A rail that
// was refused at the start gets one attempt and does not hold up the others.
bool restorePmuRails(uint8_t &nextRail);

} // namespace fw::board
