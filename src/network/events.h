#pragma once

#include "station_retry.h"

namespace fw::network {

// The event task only records what happened. taskNetwork takes the requests
// and does all work on the interfaces.
struct Requests
{
    StationRetry::Request station;
    bool renewVpn;
    uint32_t renewVpnAt;
};

// At each start of taskNetwork.
void listenToEvents();
Requests takeRequests();

// The outcome of an attempt, or new settings, from taskNetwork.
void stationConnected();
void restartStationRetry();

} // namespace fw::network
