// The modem link: every transition, the events that a phase refuses and the next attempt.
#include "ppp_fsm.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace fw::network;
using Phase = PppPhase;
using Why = PppReason;

static constexpr int16_t port = 1;

// A core in the wanted phase, as an owner gets there.
static void enter(PppCore &core, Phase phase, uint32_t now)
{
    switch (phase)
    {
    case Phase::Off:
        return;
    case Phase::Stopping:
        assert(core.restart(Why::Boot, now));
        break;
    case Phase::Starting:
        assert(core.restart(Why::Boot, now) && core.released(now));
        break;
    case Phase::Online:
        assert(core.restart(Why::Boot, now) && core.released(now));
        core.result(Why::None, port, now);
        break;
    case Phase::Waiting:
        assert(core.restart(Why::Boot, now) && core.released(now));
        core.result(Why::NoSim, port, now);
        break;
    }
    assert(core.phase() == phase);
}

static void transitions()
{
    constexpr Phase phases[] = {Phase::Off, Phase::Starting, Phase::Online, Phase::Stopping, Phase::Waiting};
    for (const Phase from : phases)
    {
        // Only a settled phase can be taken down.
        {
            PppCore core;
            enter(core, from, 100);
            const bool settled = from == Phase::Off || from == Phase::Online || from == Phase::Waiting;
            const Why before = core.reason();
            assert(core.restart(Why::Silent, 200) == settled);
            assert(core.phase() == (settled ? Phase::Stopping : from));
            assert(core.reason() == (settled ? Why::Silent : before));
        }
        // Released only after a restart: the one way to Starting.
        {
            PppCore core;
            enter(core, from, 100);
            const Why before = core.reason();
            assert(core.released(200) == (from == Phase::Stopping));
            assert(core.phase() == (from == Phase::Stopping ? Phase::Starting : from));
            assert(core.reason() == before);
        }
        // Only a start can fail; it goes down the same way and then waits.
        {
            PppCore core;
            enter(core, from, 100);
            const Why before = core.reason();
            assert(core.failed(Why::NoModem, 200) == (from == Phase::Starting));
            assert(core.phase() == (from == Phase::Starting ? Phase::Stopping : from));
            assert(core.reason() == (from == Phase::Starting ? Why::NoModem : before));
            if (from == Phase::Starting)
            {
                assert(!core.failed(Why::Wiring, 201));
                assert(core.released(202) && core.phase() == Phase::Waiting && core.reason() == Why::NoModem);
                core.result(Why::NoModem, port, 203);
                assert(core.phase() == Phase::Waiting && core.status().next.leftMs(203) == 60000);
            }
        }
        // The link as the owner sees it.
        {
            PppCore core;
            enter(core, from, 100);
            const Why before = core.reason();
            core.observe(true, true, 200);
            const bool comes = from == Phase::Off || from == Phase::Waiting;
            assert(core.phase() == (comes ? Phase::Online : from));
            assert(core.reason() == (comes ? Why::None : before));
        }
        {
            PppCore core;
            enter(core, from, 100);
            const Why before = core.reason();
            core.observe(false, true, 200);
            assert(core.phase() == (from == Phase::Online ? Phase::Waiting : from));
            assert(core.reason() == (from == Phase::Online ? Why::LinkLost : before));
        }
        // The modem is no longer selected: nothing waits, a session goes on.
        {
            PppCore core;
            enter(core, from, 100);
            core.observe(false, false, 200);
            const Phase expected = from == Phase::Online ? Phase::Waiting : from == Phase::Waiting ? Phase::Off : from;
            assert(core.phase() == expected);
            core.observe(false, false, 201);
            assert(core.phase() == (from == Phase::Online || from == Phase::Waiting ? Phase::Off : from));
        }
        {
            PppCore core;
            enter(core, from, 100);
            core.observe(true, false, 200);
            assert(core.phase() == (from == Phase::Online || from == Phase::Off || from == Phase::Waiting ? Phase::Online : from));
        }
    }
}

// How attempts that leave the modem alone change the phase, and when a next one comes.
static void results()
{
    constexpr Why refusals[] = {Why::SettingsChanged, Why::Disabled, Why::BadSettings, Why::Cooldown, Why::Wiring};
    for (const Why why : refusals)
        for (const Phase from : {Phase::Off, Phase::Online, Phase::Waiting})
        {
            PppCore core;
            enter(core, from, 100);
            core.result(why, port, 1000);
            if (from == Phase::Online)
                assert(core.phase() == Phase::Online && core.reason() == Why::None && !core.status().scheduled);
            else if (why == Why::Disabled)
                assert(core.phase() == Phase::Off && core.reason() == why && !core.status().scheduled);
            else
                assert(core.phase() == Phase::Waiting && core.reason() == why && core.status().scheduled &&
                       core.status().next.leftMs(1000) == (why == Why::BadSettings ? 600000u : from == Phase::Waiting ? 120000u : 60000u));
            assert(!core.waitsForSettings());
        }
    // A success outside of a start is not an outcome.
    PppCore core;
    core.result(Why::None, port, 0);
    assert(core.phase() == Phase::Off && core.reason() == Why::None);
    // A result cannot end a teardown.
    assert(core.restart(Why::Boot, 1));
    core.result(Why::NoSim, port, 2);
    assert(core.phase() == Phase::Stopping && core.reason() == Why::Boot);
}

// After 1, 2 and 5 minutes, then each 10, until a session stands again.
static void ladder(uint32_t now)
{
    PppCore core;
    for (int round = 0; round < 2; ++round)
    {
        for (const uint32_t wait : {60000u, 120000u, 300000u, 600000u, 600000u})
        {
            assert(core.restart(Why::Boot, now) && core.released(now));
            core.result(Why::NoNetwork, port, now);
            assert(core.status().next.leftMs(now) == wait);
            assert(core.due(port, false, now + wait - 1) == -1 && core.due(port, false, now + wait) == port);
            now += wait;
        }
        if (round == 0) // A session made by an attempt.
        {
            assert(core.restart(Why::Boot, now) && core.released(now));
            core.result(Why::None, port, now);
            core.observe(false, true, now += 1000);
        }
    }
    core.observe(true, true, now); // One that comes by itself.
    core.observe(false, true, now += 1000);
    assert(core.restart(Why::LinkLost, now) && core.released(now));
    // A half made driver goes down the same way, with the same wait at once.
    assert(core.failed(Why::NoModem, now) && core.released(now) && core.status().next.leftMs(now) == 60000);
    core.result(Why::NoModem, port, now);
    assert(core.status().next.leftMs(now) == 60000);
}

// What a try soon cannot help waits long, and a PIN is not tried until the SIM locks itself.
static void longWaits()
{
    for (const Why why : {Why::SimPin, Why::SimPuk, Why::BadSettings})
    {
        PppCore core;
        for (int i = 0; i < 3; ++i)
        {
            assert(core.restart(Why::Boot, 700000u * i) && core.released(700000u * i));
            core.result(why, port, 700000u * i);
            assert(core.status().next.leftMs(700000u * i) == 600000);
        }
        // They do not count for the others.
        assert(core.restart(Why::Boot, 2800000) && core.released(2800000));
        core.result(Why::NoNetwork, port, 2800000);
        assert(core.status().next.leftMs(2800000) == 60000);
    }
}

// The next attempt, also across the wrap of the clock.
static void nextAttempt(uint32_t start)
{
    PppCore core;
    assert(core.due(port, false, start) == port); // At the start nothing holds it back.
    assert(core.due(-1, false, start) == -1);
    assert(core.due(port, true, start) == -1);
    enter(core, Phase::Waiting, start);
    assert(core.due(port, false, start) == -1);
    assert(core.due(port, false, start + 59999) == -1);
    assert(core.status().next.leftMs(start + 59999) == 1);
    assert(core.due(port, false, start + 60000) == port);
    assert(core.status().next.leftMs(start + 60000) == 0);

    // After a lost link the wait is a minute, counted from when it was lost.
    core.observe(true, true, start + 1);
    core.lost(start + 5000, 60000);
    core.observe(false, true, start + 6000);
    assert(core.phase() == Phase::Waiting && core.reason() == Why::LinkLost);
    assert(core.due(port, false, start + 64999) == -1);
    assert(core.due(port, false, start + 65000) == port);
    // A repeated and a late loss move the time again; the phase stays.
    core.lost(start + 70000, 60000);
    core.lost(start + 80000, 60000);
    assert(core.phase() == Phase::Waiting && core.due(port, false, start + 139999) == -1);
    assert(core.due(port, false, start + 140000) == port);
    // A link that comes up by itself in Waiting.
    core.observe(true, true, start + 90000);
    assert(core.phase() == Phase::Online && core.reason() == Why::None && !core.status().scheduled);
    assert(core.due(port, true, start + 700000) == -1);
}

// The settings lock was busy: the same controller again after 30 s.
static void busy(uint32_t start)
{
    for (const Phase from : {Phase::Off, Phase::Online, Phase::Waiting})
    {
        PppCore core;
        enter(core, from, start);
        core.result(Why::SettingsBusy, port, start);
        assert(core.waitsForSettings());
        assert(core.phase() == (from == Phase::Online ? Phase::Online : Phase::Waiting));
        assert(core.reason() == (from == Phase::Online ? Why::None : Why::SettingsBusy));
        const PppStatus status = core.status();
        assert(status.scheduled && status.next.leftMs(start) == 30000);
        // Also with a link that stands, and whatever a loss says.
        core.lost(start + 1, 60000);
        assert(core.due(port, true, start + 29999) == -1 && core.waitsForSettings());
        assert(core.due(port, true, start + 30000) == port && !core.waitsForSettings());
    }
    // Another controller in the settings cancels it; then a minute.
    PppCore core;
    core.result(Why::SettingsBusy, port, start);
    assert(core.due(2, false, start + 100) == -1 && !core.waitsForSettings());
    assert(core.due(port, false, start + 60099) == -1);
    assert(core.due(port, false, start + 60100) == port);
    // A new owner task does not wait for the old one.
    core.result(Why::SettingsBusy, port, start);
    core.forgetSettingsRetry();
    assert(!core.waitsForSettings());
}

// Thirty seconds between two starts.
static void spacing(uint32_t start)
{
    PppCore core;
    assert(core.coolingMs(0) == 0 && core.coolingMs(start) == 0);
    assert(core.restart(Why::Boot, start));
    assert(core.coolingMs(start) == 30000 && core.coolingMs(start + 29999) == 1);
    assert(core.coolingMs(start + 30000) == 0);
    assert(core.released(start + 1));
    // A restart that was refused does not move it.
    assert(!core.restart(Why::Silent, start + 20000));
    assert(core.coolingMs(start + 29999) == 1);
}

// Several restarts in a row, with and without success.
static void again()
{
    PppCore core;
    uint32_t now = UINT32_MAX - 100000;
    for (int i = 0; i < 6; ++i, now += 31000)
    {
        assert(core.restart(i % 2 ? Why::Silent : Why::LinkLost, now));
        assert(!core.restart(Why::Boot, now));
        assert(core.released(now) && !core.released(now));
        assert(!core.restart(Why::Boot, now));
        if (i % 3 == 0)
        {
            assert(core.failed(Why::Wiring, now) && !core.restart(Why::Boot, now));
            assert(core.released(now) && core.phase() == Phase::Waiting);
            core.result(Why::Wiring, port, now);
        }
        else
        {
            core.result(i % 3 == 1 ? Why::None : Why::NoNetwork, port, now);
        }
        assert(core.phase() == (i % 3 == 1 ? Phase::Online : Phase::Waiting));
    }
}

static void names()
{
    assert(!std::strcmp(pppPhaseName(Phase::Off), "off") && !std::strcmp(pppPhaseName(Phase::Starting), "starting"));
    assert(!std::strcmp(pppPhaseName(Phase::Online), "online") && !std::strcmp(pppPhaseName(Phase::Stopping), "stopping"));
    assert(!std::strcmp(pppPhaseName(Phase::Waiting), "waiting"));
    constexpr const char *expected[] = {"", "boot", "link_lost", "silent", "settings_busy", "settings_changed",
                                        "disabled", "bad_settings", "cooldown", "wiring", "no_modem", "no_sim",
                                        "sim_pin", "sim_puk", "sim_error", "no_network", "no_session"};
    static_assert(sizeof(expected) / sizeof(expected[0]) == unsigned(Why::NoSession) + 1);
    for (unsigned i = 0; i <= unsigned(Why::NoSession); ++i)
        assert(!std::strcmp(pppReasonName(Why(i)), expected[i]));
}

int main()
{
    transitions();
    results();
    for (const uint32_t start : {0u, 1000u, UINT32_MAX - 100000u, UINT32_MAX - 5u})
    {
        nextAttempt(start);
        ladder(start);
        busy(start);
        spacing(start);
    }
    longWaits();
    again();
    names();
    puts("PPP state passed");
}
