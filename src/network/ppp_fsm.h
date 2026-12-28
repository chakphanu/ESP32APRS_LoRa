#pragma once

// The modem link as a state machine: its phase, why, and when it is tried again. No I/O.
#include "core/fsm.h"
#include "millis_timer.h"
#include "uplink_policy.h"

namespace fw::network {

// The driver of the modem is ended only in Stopping, and Starting follows only from there.
enum class PppPhase : uint8_t { Off, Starting, Online, Stopping, Waiting };
enum class PppEvent : uint8_t { Restart, Released, Failed, Result, LinkUp, LinkDown, Deselected };
// The names below are in the same order.
enum class PppReason : uint8_t
{
    None, Boot, LinkLost, Silent, SettingsBusy, SettingsChanged, Disabled, BadSettings, Cooldown, Wiring,
    NoModem, NoSim, SimPin, SimPuk, SimError, NoNetwork, NoSession
};

constexpr const char *pppPhaseName(PppPhase phase)
{
    constexpr const char *names[] = {"off", "starting", "online", "stopping", "waiting"};
    return names[static_cast<uint8_t>(phase)];
}

constexpr const char *pppReasonName(PppReason reason)
{
    constexpr const char *names[] = {"", "boot", "link_lost", "silent", "settings_busy", "settings_changed",
                                     "disabled", "bad_settings", "cooldown", "wiring", "no_modem", "no_sim",
                                     "sim_pin", "sim_puk", "sim_error", "no_network", "no_session"};
    return names[static_cast<uint8_t>(reason)];
}

// Another try soon can help. Not with settings that have to be changed first; and a SIM
// that refuses its PIN locks itself after three tries.
constexpr bool pppRetriesSoon(PppReason reason)
{
    return reason != PppReason::Disabled && reason != PppReason::BadSettings && reason != PppReason::SimPin &&
           reason != PppReason::SimPuk;
}

// What a reader of another task gets.
struct PppStatus
{
    PppPhase phase = PppPhase::Off;
    PppReason reason = PppReason::None;
    bool scheduled = false; // next holds the time of the next attempt.
    MillisTimer next;

    // Seconds to the next attempt, -1 if none is scheduled.
    int32_t retrySeconds(uint32_t now) const
    {
        return scheduled ? static_cast<int32_t>((next.leftMs(now) + 999) / 1000) : -1;
    }
};

// taskNetwork owns it and supplies the time.
class PppCore
{
public:
    static constexpr uint32_t settingsRetryMs = 30000;
    static constexpr uint32_t startSpacingMs = 30000;
    static constexpr uint32_t longWaitMs = 600000;

    constexpr PppPhase phase() const { return machine_.state(); }
    constexpr PppReason reason() const { return machine_.snapshot().reason; }
    bool waitsForSettings() const { return busyController_ >= 0; }

    // A new owner task does not wait for what held the last one back.
    void forgetSettingsRetry() { busyController_ = -1; }

    // How long the next start still has to wait for the last one.
    uint32_t coolingMs(uint32_t now) const
    {
        const uint32_t since = now - startedMs_;
        return started_ && since < startSpacingMs ? startSpacingMs - since : 0;
    }

    // An attempt begins that takes the modem down.
    bool restart(PppReason why, uint32_t now)
    {
        if (!dispatch(PppEvent::Restart, why, now))
            return false;
        aborting_ = false;
        started_ = true;
        startedMs_ = now;
        return true;
    }

    // Its users have let go and it is down: start it, or after a failed start wait.
    bool released(uint32_t now)
    {
        if (!dispatch(PppEvent::Released, reason(), now))
            return false;
        if (aborting_)
            next_.restart(now, waitAfter(reason()));
        return true;
    }

    // A start that got no further than a half made driver goes down the same way.
    bool failed(PppReason why, uint32_t now)
    {
        if (!dispatch(PppEvent::Failed, why, now))
            return false;
        aborting_ = true;
        return true;
    }

    // How an attempt ended, also one that left the modem alone. Sets the next one.
    void result(PppReason why, int16_t controller, uint32_t now)
    {
        if (why == PppReason::SettingsBusy)
        {
            busyController_ = controller;
            busySinceMs_ = now;
        }
        else
        {
            if (why == PppReason::None)
                failures_ = 0;
            next_.restart(now, waitAfter(why));
            if (why != PppReason::None && pppRetriesSoon(why) && failures_ < UINT8_MAX)
                ++failures_;
        }
        dispatch(PppEvent::Result, why, now);
    }

    // The link went at atMs: the next attempt is delayMs after that.
    void lost(uint32_t atMs, uint32_t delayMs) { next_.restart(atMs, delayMs); }

    // The link in this pass, and whether the settings still select a modem.
    void observe(bool up, bool selected, uint32_t now)
    {
        if (up)
        {
            failures_ = 0;
            dispatch(PppEvent::LinkUp, PppReason::None, now);
        }
        else if (phase() == PppPhase::Online)
            dispatch(PppEvent::LinkDown, PppReason::LinkLost, now);
        else if (!selected)
            dispatch(PppEvent::Deselected, PppReason::Disabled, now);
    }

    // The controller to try now, or -1.
    int16_t due(int16_t controller, bool up, uint32_t now)
    {
        if (busyController_ >= 0)
        {
            if (controller != busyController_)
            {
                busyController_ = -1;
                result(PppReason::SettingsChanged, controller, now);
            }
            else if (now - busySinceMs_ >= settingsRetryMs)
            {
                busyController_ = -1;
                return controller;
            }
            return -1;
        }
        return controller >= 0 && !up && next_.due(now) ? controller : int16_t{-1};
    }

    PppStatus status() const
    {
        PppStatus out{phase(), reason(), waitsForSettings() || phase() == PppPhase::Waiting, next_};
        if (waitsForSettings())
            out.next.restart(busySinceMs_, settingsRetryMs);
        return out;
    }

private:
    using Decision = fsm::Decision<PppPhase, PppReason>;

    uint32_t waitAfter(PppReason why) const { return pppRetriesSoon(why) ? modemRetryMs(failures_) : longWaitMs; }

    static constexpr Decision rule(PppPhase phase, PppEvent event, PppReason why, PppReason current, bool aborting)
    {
        using Phase = PppPhase;
        const bool idle = phase == Phase::Off || phase == Phase::Waiting;
        switch (event)
        {
        case PppEvent::Restart:
            if (idle || phase == Phase::Online)
                return Decision::transition(Phase::Stopping, why);
            break;
        case PppEvent::Released:
            if (phase == Phase::Stopping)
                return Decision::transition(aborting ? Phase::Waiting : Phase::Starting, current);
            break;
        case PppEvent::Failed:
            if (phase == Phase::Starting)
                return Decision::transition(Phase::Stopping, why);
            break;
        case PppEvent::Result:
            if (phase == Phase::Starting)
                return Decision::transition(why == PppReason::None ? Phase::Online : Phase::Waiting, why);
            if (phase == Phase::Online) // The session goes on as it is.
                return Decision::unchanged(PppReason::None);
            if (idle && why != PppReason::None)
                return Decision::transition(why == PppReason::Disabled ? Phase::Off : Phase::Waiting, why);
            break;
        case PppEvent::LinkUp: // Also a session that comes back by itself.
            if (idle)
                return Decision::transition(Phase::Online, why);
            break;
        case PppEvent::LinkDown:
            if (phase == Phase::Online)
                return Decision::transition(Phase::Waiting, why);
            break;
        case PppEvent::Deselected:
            if (phase == Phase::Waiting)
                return Decision::transition(Phase::Off, why);
            break;
        }
        return Decision::reject(current);
    }

    bool dispatch(PppEvent event, PppReason why, uint32_t now)
    {
        const PppReason current = reason();
        const bool aborting = aborting_;
        const auto outcome = machine_.dispatch(event, now, [why, current, aborting](PppPhase phase, PppEvent input) {
            return rule(phase, input, why, current, aborting);
        });
        return outcome == fsm::Outcome::Changed || outcome == fsm::Outcome::Unchanged;
    }

    fsm::Machine<PppPhase, PppEvent, PppReason> machine_{PppPhase::Off, PppEvent::Deselected, PppReason::None, 0};
    MillisTimer next_; // Due at the start.
    uint32_t startedMs_ = 0;
    uint32_t busySinceMs_ = 0;
    int16_t busyController_ = -1;
    uint8_t failures_ = 0; // Attempts since the last session.
    bool started_ = false;
    bool aborting_ = false;
};

} // namespace fw::network
