#pragma once

// The VPN tunnel as a state machine: what it is bound to and what the server does. No I/O.
#include "core/fsm.h"
#include "wireguard_vpn.h"

namespace fw::network {

// Off and Waiting have no tunnel to talk through. Detached is bound to no link: nothing is sent.
enum class VpnPhase : uint8_t { Off, Waiting, Detached, Connecting, Online, Offline };
enum class VpnEvent : uint8_t { Wait, SetUp, Release, Attach, AttachFailed, Answer };
enum class VpnReason : uint8_t { None, NoUplink, NoAddress, BadKey, NoRandom, UplinkGone, NoLink };

constexpr bool vpnHasTunnel(VpnPhase phase) { return phase != VpnPhase::Off && phase != VpnPhase::Waiting; }

// What the pages show while the settings have the VPN on. With a tunnel the age of the last
// handshake decides, which is newer than the last look at it.
constexpr VpnState vpnState(VpnPhase phase, VpnReason reason, bool uplink, bool handshaken, bool recent)
{
    if (reason == VpnReason::BadKey)
        return VpnState::BadKey;
    if (!vpnHasTunnel(phase))
        return reason == VpnReason::NoAddress && uplink ? VpnState::NoAddress : VpnState::Waiting;
    if (!uplink)
        return VpnState::Waiting;
    if (!handshaken)
        return VpnState::Connecting;
    return recent ? VpnState::Online : VpnState::Offline;
}

// taskNetwork owns it and supplies the time.
class VpnCore
{
public:
    constexpr VpnPhase phase() const { return machine_.state(); }
    constexpr VpnReason reason() const { return machine_.snapshot().reason; }
    bool waitsForSetUp() const { return phase() == VpnPhase::Waiting; }
    // The tunnel has to be bound to the present uplink, also for the first time.
    bool moves() const { return moving_; }

    // No uplink, or no address of the server yet.
    void waitForSetUp(VpnReason why, uint32_t now) { dispatch(VpnEvent::Wait, why, now); }

    // The set-up is over: a tunnel that follows the uplink, or why there is none.
    void setUp(VpnReason failure, uint32_t now)
    {
        if (!vpnHasTunnel(phase()))
        {
            moving_ = false;
            answered_ = false;
        }
        dispatch(VpnEvent::SetUp, failure, now);
    }

    void move() { moving_ = true; } // The uplink has changed, or a new start is asked for.
    void moved(uint32_t now)
    {
        moving_ = false;
        dispatch(VpnEvent::Attach, VpnReason::None, now);
    }
    void noLink(uint32_t now) { dispatch(VpnEvent::AttachFailed, VpnReason::NoLink, now); }
    void released(uint32_t now) { dispatch(VpnEvent::Release, VpnReason::UplinkGone, now); }

    // Whether the server answers. True when that is news.
    bool answers(bool yes, uint32_t now)
    {
        const bool news = yes != answered_;
        answered_ = yes;
        if (news)
            dispatch(VpnEvent::Answer, VpnReason::None, now);
        return news;
    }

private:
    using Decision = fsm::Decision<VpnPhase, VpnReason>;

    static constexpr Decision rule(VpnPhase phase, VpnEvent event, VpnReason why, VpnReason current, bool answered)
    {
        using Phase = VpnPhase;
        const bool tunnel = vpnHasTunnel(phase);
        switch (event)
        {
        case VpnEvent::Wait:
            if (!tunnel)
                return Decision::transition(Phase::Waiting, why);
            break;
        case VpnEvent::SetUp:
            if (!tunnel)
                return Decision::transition(why == VpnReason::None ? Phase::Connecting : Phase::Off, why);
            break;
        case VpnEvent::Release:
            if (tunnel)
                return Decision::transition(Phase::Detached, why);
            break;
        case VpnEvent::Attach:
            if (phase == Phase::Detached)
                return Decision::transition(answered ? Phase::Online : Phase::Connecting, why);
            if (tunnel)
                return Decision::unchanged(why);
            break;
        case VpnEvent::AttachFailed:
            if (tunnel)
                return Decision::unchanged(why);
            break;
        case VpnEvent::Answer:
            if (phase == Phase::Online && !answered)
                return Decision::transition(Phase::Offline, why);
            if ((phase == Phase::Connecting || phase == Phase::Offline) && answered)
                return Decision::transition(Phase::Online, why);
            break;
        }
        return Decision::reject(current);
    }

    void dispatch(VpnEvent event, VpnReason why, uint32_t now)
    {
        const VpnReason current = reason();
        const bool answered = answered_;
        machine_.dispatch(event, now, [why, current, answered](VpnPhase phase, VpnEvent input) {
            return rule(phase, input, why, current, answered);
        });
    }

    fsm::Machine<VpnPhase, VpnEvent, VpnReason> machine_{VpnPhase::Off, VpnEvent::Wait, VpnReason::None, 0};
    bool moving_ = true;
    bool answered_ = false; // What the log said last about the server.
};

} // namespace fw::network
