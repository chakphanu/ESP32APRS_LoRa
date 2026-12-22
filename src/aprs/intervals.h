#pragma once

#include "config.h"
#include "settings/intervals.h"
#include <algorithm>

// How often this station sends, in seconds. AT takes any number, so the sender itself never
// goes below the shortest interval that the web pages allow: with 0 it would send without a
// pause. In src/aprs only this file reads these settings.
namespace fw::aprs {

namespace shortest = settings::shortest;
constexpr uint32_t secondsOf(uint32_t setting, int least) { return std::max(setting, static_cast<uint32_t>(least)); }

inline uint32_t igateInterval() { return secondsOf(config.igate_interval, shortest::beacon); }
inline uint32_t digiInterval() { return secondsOf(config.digi_interval, shortest::beacon); }
inline uint32_t weatherInterval() { return secondsOf(config.wx_interval, shortest::weather); }
inline uint32_t telemetryInterval() { return secondsOf(config.tlm0_data_interval, shortest::telemetry); }
inline uint32_t telemetryNamesInterval() { return secondsOf(config.tlm0_info_interval, shortest::telemetry); }
inline uint32_t trackerInterval() { return secondsOf(config.trk_interval, shortest::tracker); }
// The three of SmartBeacon.
inline uint32_t standingInterval() { return secondsOf(config.trk_slowinterval, shortest::standing); }
inline uint32_t movingInterval() { return secondsOf(config.trk_maxinterval, shortest::moving); }
inline uint32_t turnInterval() { return secondsOf(config.trk_mininterval, shortest::turn); }

} // namespace fw::aprs
