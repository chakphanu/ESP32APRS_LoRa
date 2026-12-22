#pragma once
#include "config.h"
#include <atomic>
struct RadioLock { explicit operator bool() const { return true; } };
inline RadioLock APRS_tryRadioConfig() { return {}; }
inline bool APRS_init(Configuration *) { return true; }
inline bool APRS_init2(Configuration *) { return true; }
inline bool APRS_rf2TxBusy() { return false; }
extern std::atomic<bool> ax25_stateTx;
