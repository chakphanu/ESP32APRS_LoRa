#pragma once

// When the network task probes its uplinks and what a result makes it do.
// No I/O: the caller pings and passes in the answers, the links and the time.

#include <stdint.h>
#include "millis_timer.h"

namespace fw::network {

// One interface that can carry traffic to the Internet.
struct Interface
{
    bool enabled; // The settings use it.
    bool link;    // Associated with a network, or the modem netif is up.
    bool ip;      // Ready to send from its own address.
};

// The access point is a service of its own and no uplink.
struct Links
{
    Interface station;
    Interface modem;
};

enum class Route : uint8_t { None, Station, Modem };

// lwIP prefers the station (route priority 100) over PPP (20).
constexpr Route defaultRoute(const Links &links)
{
    return links.station.ip ? Route::Station : links.modem.ip ? Route::Modem : Route::None;
}

constexpr bool online(const Links &links) { return defaultRoute(links) != Route::None; }

// Only a station with an address has a gateway that can be silent.
constexpr bool probeGateway(const Links &links) { return links.station.enabled && links.station.ip; }

constexpr bool modemLinkLost(const Links &links)
{
    return links.modem.enabled && links.modem.ip && !links.modem.link;
}

// Only a modem that carries the traffic can gain from the answer, else nothing is sent.
constexpr bool probeInternet(const Links &links)
{
    return links.modem.enabled && links.modem.link && defaultRoute(links) == Route::Modem;
}

// How long after a try of the modem that did not help the next one comes: soon at first,
// for a short fault of the network, then seldom.
constexpr uint32_t modemRetryMs(unsigned failures)
{
    constexpr uint32_t waits[] = {60000, 120000, 300000, 600000};
    constexpr unsigned last = sizeof(waits) / sizeof(waits[0]) - 1;
    return waits[failures < last ? failures : last];
}

// The health passes of the network task. A gateway that stays silent rebuilds the
// station. An Internet address is probed over the default route, so its silence
// counts against the modem only while that route is the modem's.
class HealthCheck
{
public:
    static constexpr uint32_t firstMs = 10000;       // Task start or station rebuild.
    static constexpr uint32_t periodMs = 600000;
    static constexpr uint32_t reconnectedMs = 60000; // The station is up again.
    static constexpr uint32_t clockSetMs = 2000;
    static constexpr uint32_t serverHeardMs = 300000;
    static constexpr uint32_t modemPeriodMs = 60000;
    static constexpr uint8_t silentLimit = 3; // One lost ping is no fault of the modem.

    // Every reason to look sooner or later replaces the pending delay.
    void restart(uint32_t now, uint32_t delayMs) { timer_.restart(now, delayMs); }

    // True starts a pass and arms the next one.
    bool due(uint32_t now)
    {
        if (!timer_.due(now) || rebuild_.active(now, reconnectedMs))
            return false;
        timer_.restart(now, periodMs);
        return true;
    }

    // The pass rebuilt the station. Whoever asks, the next one waits.
    void stationRebuilt(uint32_t now) { rebuild_.start(now); }

    // The pass of the modem has a period of its own.
    bool modemDue(uint32_t now)
    {
        if (!modemTimer_.due(now))
            return false;
        modemTimer_.restart(now, modemPeriodMs);
        return true;
    }

    // Without its link the modem is not silent, and a new session starts the count again.
    void modemDown() { silent_ = 0; }

    // True asks the modem owner for a restart. Each one that brought no answer makes the
    // wait for the next longer.
    bool restartLostModem(const Links &links, uint32_t now)
    {
        return modemLinkLost(links) && allowModemRestart(now);
    }

    bool restartSilentModem(const Links &links, bool internetAnswered, uint32_t now)
    {
        if (internetAnswered || defaultRoute(links) != Route::Modem)
        {
            silent_ = 0;
            if (internetAnswered)
                restarts_ = 0;
            return false;
        }
        if (silent_ < silentLimit)
            ++silent_;
        return silent_ == silentLimit && allowModemRestart(now);
    }

private:
    // A time span that begins with an action. Wrap-safe while it is asked for.
    class Hold
    {
    public:
        void start(uint32_t now)
        {
            since_ = now;
            on_ = true;
        }

        bool active(uint32_t now, uint32_t spanMs)
        {
            if (on_ && now - since_ >= spanMs)
                on_ = false;
            return on_;
        }

    private:
        uint32_t since_ = 0;
        bool on_ = false;
    };

    bool allowModemRestart(uint32_t now)
    {
        if (restarts_ && modem_.active(now, modemRetryMs(restarts_ - 1u)))
            return false;
        modem_.start(now);
        silent_ = 0;
        if (restarts_ < UINT8_MAX)
            ++restarts_;
        return true;
    }

    MillisTimer timer_;
    Hold rebuild_;
    Hold modem_;
    MillisTimer modemTimer_;
    uint8_t silent_ = 0;   // Passes in a row without an answer.
    uint8_t restarts_ = 0; // Since the last answer.
};

} // namespace fw::network
