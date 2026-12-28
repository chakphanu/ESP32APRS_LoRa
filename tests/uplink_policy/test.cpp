#include "uplink_policy.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace fw::network;

namespace {

constexpr Interface off{false, false, false};
constexpr Interface down{true, false, false};
constexpr Interface up{true, true, true};

// The pass as the network task runs it, with the answers of the pings given.
struct Task
{
    HealthCheck health;
    Links links{off, off};
    bool gatewayAnswers = true;
    bool internetAnswers = true;
    uint32_t now = 0;
    int gatewayPings = 0;
    int internetPings = 0;
    int rebuilds = 0;
    int restarts = 0;

    void boot(uint32_t at)
    {
        now = at;
        health.restart(now, HealthCheck::firstMs);
    }

    void pass()
    {
        if (!links.modem.ip)
            health.modemDown();
        if (!online(links))
            return;
        if (health.due(now) && probeGateway(links))
        {
            ++gatewayPings;
            if (!gatewayAnswers)
            {
                ++rebuilds;
                health.stationRebuilt(now);
                health.restart(now, HealthCheck::reconnectedMs);
            }
        }
        if (!health.modemDue(now))
            return;
        if (health.restartLostModem(links, now))
        {
            ++restarts;
        }
        else if (probeInternet(links))
        {
            ++internetPings;
            if (health.restartSilentModem(links, internetAnswers, now))
                ++restarts;
        }
    }

    // clockSetEveryMs: the worst caller, which asks for an early pass again and again.
    void run(uint32_t spanMs, uint32_t clockSetEveryMs = 0)
    {
        for (uint32_t elapsed = 0; elapsed < spanMs; elapsed += 500)
        {
            now += 500;
            if (clockSetEveryMs && elapsed % clockSetEveryMs == 0)
                health.restart(now, HealthCheck::clockSetMs);
            pass();
        }
    }
};

void routes()
{
    static_assert(defaultRoute({off, off}) == Route::None);
    static_assert(defaultRoute({down, down}) == Route::None);
    static_assert(defaultRoute({up, off}) == Route::Station);
    static_assert(defaultRoute({down, up}) == Route::Modem);
    static_assert(defaultRoute({up, up}) == Route::Station);
    static_assert(!online({down, down}) && online({off, up}) && online({up, down}));
    // Without an address there is no gateway: the station retry reconnects, not a ping.
    static_assert(!probeGateway({off, up}) && !probeGateway({down, up}) && probeGateway({up, off}));
    static_assert(!probeInternet({up, off}) && !probeInternet({up, down}) && probeInternet({down, up}));
    static_assert(!probeInternet({up, up})); // The answer would come by the station.
}

void noLink()
{
    for (Links links : {Links{off, off}, Links{down, off}, Links{down, down}})
    {
        Task task;
        task.links = links;
        task.gatewayAnswers = task.internetAnswers = false;
        task.boot(0);
        task.run(3600000);
        assert(!task.gatewayPings && !task.internetPings && !task.rebuilds && !task.restarts);
    }
}

void schedule()
{
    Task task;
    task.links = {up, off};
    task.boot(1000);
    task.run(HealthCheck::firstMs - 500);
    assert(task.gatewayPings == 0);
    task.run(500);
    assert(task.gatewayPings == 1);
    task.run(HealthCheck::periodMs - 500);
    assert(task.gatewayPings == 1);
    task.run(500);
    assert(task.gatewayPings == 2);

    task.health.restart(task.now, HealthCheck::serverHeardMs);
    task.run(HealthCheck::serverHeardMs - 500);
    assert(task.gatewayPings == 2);
    task.run(500);
    assert(task.gatewayPings == 3 && !task.rebuilds && !task.internetPings);
}

// PPP left out and PPP compiled but switched off: nothing of the modem counts.
void modemDisabled()
{
    for (bool link : {false, true})
    {
        Task task;
        task.links = {up, {false, link, false}};
        task.internetAnswers = false;
        task.boot(0);
        task.run(3600000);
        assert(task.gatewayPings && !task.internetPings && !task.rebuilds && !task.restarts);
    }
}

void lanWithoutInternet()
{
    for (Interface modem : {off, down, up})
    {
        Task task;
        task.links = {up, modem};
        task.internetAnswers = false;
        task.boot(0);
        task.run(3600000, 4000);
        assert(task.gatewayPings && !task.rebuilds && !task.restarts);
        assert(!task.internetPings);
    }
}

void deadGateway()
{
    Task task;
    task.links = {up, off};
    task.gatewayAnswers = false;
    task.boot(0);
    task.run(HealthCheck::firstMs);
    assert(task.rebuilds == 1);
    // Without another reason to look, one rebuild per reconnect delay.
    task.run(HealthCheck::reconnectedMs - 500);
    assert(task.rebuilds == 1);
    task.run(500);
    assert(task.rebuilds == 2);
    // A clock pass every few seconds cannot make it faster.
    task.run(3600000, 4000);
    assert(task.rebuilds >= 50 && task.rebuilds <= 62);
    assert(!task.restarts);

    // The rule is the same with a modem next to it, and the modem stays.
    Task both;
    both.links = {up, up};
    both.gatewayAnswers = both.internetAnswers = false;
    both.boot(0);
    both.run(HealthCheck::firstMs);
    assert(both.rebuilds == 1 && !both.internetPings && !both.restarts);
}

void modemOnly()
{
    for (Interface station : {off, down})
    {
        Task task;
        task.links = {station, up};
        task.gatewayAnswers = false; // There is none to ask.
        task.boot(0);
        task.run(1800000);
        assert(task.internetPings && !task.gatewayPings && !task.restarts);

        assert(task.internetPings == 30); // One a minute.

        // Two silent passes are not enough, and an answer starts the count again.
        task.internetAnswers = false;
        task.run(2 * HealthCheck::modemPeriodMs);
        task.internetAnswers = true;
        task.run(HealthCheck::modemPeriodMs);
        task.internetAnswers = false;
        task.run(2 * HealthCheck::modemPeriodMs);
        assert(!task.restarts);
        task.run(HealthCheck::modemPeriodMs);
        assert(task.restarts == 1 && !task.rebuilds);
        // While it stays silent the restarts get rare: after 3, 3, 5 and then 10 minutes. Early
        // passes of the gateway change nothing.
        for (const uint32_t minutes : {3u, 3u, 5u, 10u, 10u, 10u})
        {
            const int before = task.restarts;
            task.run(minutes * 60000 - 60000, 4000);
            assert(task.restarts == before);
            task.run(60000, 4000);
            assert(task.restarts == before + 1);
        }
        // An answer ends that: the next silence counts from the start.
        task.internetAnswers = true;
        task.run(HealthCheck::modemPeriodMs);
        task.internetAnswers = false;
        const int before = task.restarts;
        task.run(3 * HealthCheck::modemPeriodMs);
        assert(task.restarts == before + 1);
    }
}

// The passes before a loss do not count for the session after it.
void newSession()
{
    Task task;
    task.links = {off, up};
    task.internetAnswers = false;
    task.boot(0);
    task.run(2 * HealthCheck::modemPeriodMs);
    task.links.modem = down;
    task.run(HealthCheck::modemPeriodMs);
    task.links.modem = up;
    task.run(2 * HealthCheck::modemPeriodMs);
    assert(!task.restarts);
    task.run(HealthCheck::modemPeriodMs);
    assert(task.restarts == 1);
}

void lostModemLink()
{
    Task task;
    task.links = {up, {true, false, true}};
    task.boot(0);
    task.run(HealthCheck::firstMs);
    assert(task.restarts == 1 && !task.internetPings);
    task.run(HealthCheck::modemPeriodMs - 10000, 4000);
    assert(task.restarts == 1);
    task.run(10000, 4000);
    assert(task.restarts == 2);
    task.run(HealthCheck::modemPeriodMs, 4000);
    assert(task.restarts == 2);
    task.run(HealthCheck::modemPeriodMs, 4000);
    assert(task.restarts == 3);
}

void losses()
{
    Task task;
    task.links = {up, up};
    task.internetAnswers = false;
    task.boot(0);
    task.run(HealthCheck::firstMs);
    assert(!task.restarts);
    // The station goes: the route and the evidence are the modem's now.
    task.links.station = down;
    task.run(3 * HealthCheck::modemPeriodMs);
    assert(task.restarts == 1 && !task.rebuilds);
    // Both gone: nothing is probed.
    task.links.modem = down;
    const int pings = task.internetPings + task.gatewayPings;
    task.run(3600000);
    assert(task.internetPings + task.gatewayPings == pings && task.restarts == 1);
    // Only the station returns.
    task.links.station = up;
    task.run(HealthCheck::periodMs);
    assert(task.restarts == 1 && !task.rebuilds && task.internetPings + task.gatewayPings > pings);
}

void timerWrap()
{
    Task task;
    task.links = {up, off};
    task.gatewayAnswers = false;
    task.boot(UINT32_MAX - 4000);
    task.run(HealthCheck::firstMs - 500);
    assert(task.rebuilds == 0);
    task.run(500);
    assert(task.rebuilds == 1);
    task.run(HealthCheck::reconnectedMs);
    assert(task.rebuilds == 2);

    HealthCheck health;
    const Links modem{down, {true, false, true}};
    assert(health.restartLostModem(modem, UINT32_MAX - 1000));
    assert(!health.restartLostModem(modem, modemRetryMs(0) - 1002));
    assert(health.restartLostModem(modem, modemRetryMs(0) - 1001));
}

// Over every state of both sides, a silent Internet restarts the modem only on its own route.
void everyState()
{
    for (unsigned bits = 0; bits < 64; ++bits)
    {
        const Links links{{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0},
                          {(bits & 8) != 0, (bits & 16) != 0, (bits & 32) != 0}};
        HealthCheck health;
        assert(!health.restartSilentModem(links, false, 0) && !health.restartSilentModem(links, false, 0));
        assert(health.restartSilentModem(links, false, 0) == (!links.station.ip && links.modem.ip));
        HealthCheck answered;
        assert(!answered.restartSilentModem(links, true, 0));
    }
}

} // namespace

int main()
{
    routes();
    noLink();
    schedule();
    modemDisabled();
    lanWithoutInternet();
    deadGateway();
    modemOnly();
    newSession();
    lostModemLink();
    losses();
    timerWrap();
    everyState();
    puts("Uplink policy passed");
}
