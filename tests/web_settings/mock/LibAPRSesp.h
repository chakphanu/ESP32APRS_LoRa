#pragma once
#include "config.h"
#include <cassert>

// The lock and the setup of the radios, and what the test wants them to do.
struct RadioMock
{
    bool available = true, locked = false, txBusy[2] = {}, starts = true;
    unsigned inits[2] = {};
};
inline RadioMock radioMock;
extern bool settingsHeld;

struct RadioLock
{
    bool owns;
    explicit RadioLock(bool available) : owns(available) { radioMock.locked = owns; }
    RadioLock(const RadioLock &) = delete;
    ~RadioLock() { if (owns) radioMock.locked = false; }
    explicit operator bool() const { return owns; }
};
inline RadioLock APRS_tryRadioConfig()
{
    // The order is radio, then settings.
    assert(!radioMock.locked && !settingsHeld);
    return RadioLock(radioMock.available);
}
inline bool startRadio(Configuration *cfg, unsigned index)
{
    assert(cfg == &config && radioMock.locked && !settingsHeld);
    ++radioMock.inits[index];
    return radioMock.starts;
}
inline bool APRS_init(Configuration *cfg) { return startRadio(cfg, 0); }
inline bool APRS_init2(Configuration *cfg) { return startRadio(cfg, 1); }
inline bool APRS_rf2TxBusy() { return radioMock.txBusy[1]; }
#define ax25_stateTx radioMock.txBusy[0]
