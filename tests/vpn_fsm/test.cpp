// The VPN tunnel: every transition, the events that a phase refuses and what the pages show.
#include "vpn_fsm.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace fw::network;
using Phase = VpnPhase;
using Why = VpnReason;

static constexpr Phase phases[] = {Phase::Off, Phase::Waiting, Phase::Detached,
                                   Phase::Connecting, Phase::Online, Phase::Offline};

static bool tunnel(Phase phase) { return phase != Phase::Off && phase != Phase::Waiting; }
static bool bound(Phase phase) { return tunnel(phase) && phase != Phase::Detached; }

// A core in the wanted phase, as an owner gets there.
static void enter(VpnCore &core, Phase phase)
{
    switch (phase)
    {
    case Phase::Off:
        break;
    case Phase::Waiting:
        core.waitForSetUp(Why::NoUplink, 1);
        break;
    default:
        core.setUp(Why::None, 1);
        if (phase == Phase::Online || phase == Phase::Offline)
            assert(core.answers(true, 2));
        if (phase == Phase::Offline)
            assert(core.answers(false, 3));
        if (phase == Phase::Detached)
            core.released(4);
    }
    assert(core.phase() == phase);
}

static void transitions()
{
    for (const Phase from : phases)
    {
        // Setting up is only for where there is no tunnel.
        {
            VpnCore core;
            enter(core, from);
            const Why before = core.reason();
            core.waitForSetUp(Why::NoAddress, 10);
            assert(core.phase() == (tunnel(from) ? from : Phase::Waiting));
            assert(core.reason() == (tunnel(from) ? before : Why::NoAddress));
        }
        for (const Why failure : {Why::None, Why::BadKey, Why::NoRandom})
        {
            VpnCore core;
            enter(core, from);
            const Why before = core.reason();
            core.setUp(failure, 10);
            assert(core.phase() == (tunnel(from) ? from : failure == Why::None ? Phase::Connecting : Phase::Off));
            assert(core.reason() == (tunnel(from) ? before : failure));
            if (!tunnel(from))
                assert(!core.moves()); // What was set up follows the present uplink.
        }
        // Only a bound tunnel is released, and released it stays.
        {
            VpnCore core;
            enter(core, from);
            const Why before = core.reason();
            core.released(10);
            assert(core.phase() == (tunnel(from) ? Phase::Detached : from));
            assert(core.reason() == (tunnel(from) ? Why::UplinkGone : before));
            core.released(11); // repeated
            assert(core.phase() == (tunnel(from) ? Phase::Detached : from));
        }
        // The renewal binds it again.
        {
            VpnCore core;
            enter(core, from);
            const Why before = core.reason();
            core.move();
            assert(core.moves() && core.phase() == from && core.reason() == before);
            core.noLink(10);
            assert(core.moves() && core.phase() == from);
            assert(core.reason() == (tunnel(from) ? Why::NoLink : before));
            core.moved(11);
            assert(!core.moves() && core.phase() == (from == Phase::Detached ? Phase::Connecting : from));
            if (tunnel(from))
                assert(core.reason() == Why::None);
        }
        // What the server does says nothing about a released or an absent tunnel.
        {
            VpnCore core;
            enter(core, from);
            const bool was = from == Phase::Online;
            assert(core.answers(!was, 10));
            const Phase expected = !bound(from) ? from : was ? Phase::Offline : Phase::Online;
            assert(core.phase() == expected);
            assert(!core.answers(!was, 11)); // repeated: nothing to tell
            assert(core.phase() == expected);
        }
    }
}

// What the log last said outlives a release, and ends with a new tunnel.
static void memory()
{
    VpnCore core;
    assert(core.moves()); // Nothing has been bound since the start.
    enter(core, Phase::Online);
    core.released(10);
    assert(!core.answers(true, 11) && core.phase() == Phase::Detached);
    core.move();
    core.moved(12);
    assert(core.phase() == Phase::Online);
    core.released(13);
    assert(core.answers(false, 14) && core.phase() == Phase::Detached);
    core.moved(15);
    assert(core.phase() == Phase::Connecting);
    // Several releases and renewals in a row.
    for (uint32_t now = UINT32_MAX - 2; now != 3; ++now)
    {
        core.released(now);
        assert(core.phase() == Phase::Detached);
        core.move();
        core.noLink(now);
        core.moved(now);
        assert(core.phase() == Phase::Connecting && !core.moves());
    }
    // A bad preshared key leaves a tunnel without a server: nothing changes that.
    VpnCore bad;
    bad.setUp(Why::BadKey, 1);
    bad.released(2);
    bad.move();
    bad.noLink(3);
    bad.moved(4);
    assert(!bad.answers(false, 5));
    assert(bad.phase() == Phase::Off && bad.reason() == Why::BadKey && !bad.waitsForSetUp());
}

// The values of the pages, as the flags gave them before.
static void shown()
{
    for (const Phase phase : phases)
        for (unsigned r = 0; r <= unsigned(Why::NoLink); ++r)
            for (const bool uplink : {false, true})
                for (const bool handshaken : {false, true})
                    for (const bool recent : {false, true})
                    {
                        const Why why = Why(r);
                        const VpnState state = vpnState(phase, why, uplink, handshaken, recent);
                        const VpnState expected =
                            why == Why::BadKey ? VpnState::BadKey
                            : !tunnel(phase)
                                ? (why == Why::NoAddress && uplink ? VpnState::NoAddress : VpnState::Waiting)
                            : !uplink ? VpnState::Waiting
                            : !handshaken ? VpnState::Connecting
                            : recent ? VpnState::Online : VpnState::Offline;
                        assert(state == expected);
                        assert(vpnHasTunnel(phase) == tunnel(phase));
                    }
}

int main()
{
    transitions();
    memory();
    shown();
    puts("VPN state passed");
}
