#pragma once

#include "core/fsm.h"

namespace fw::power {

enum class State : uint8_t { Awake, ParkedA, SleepingB, RestoreA, RestoreB, Starting };
enum class Event : uint8_t {
    Init, SleepCheck, EnterA, EnterB, EnterC, WakeCheckA, ForceA, WakeB,
    RestoreResult, WorkersMissing, WorkerStartResult
};
enum class Reason : uint8_t {
    None, InvalidTransition, BatteryCut, SettingsBusy, TxBusy, PauseBusy,
    ConfigChanged, NetworkBusy, ManualSuspend, SocketBusy, ClockBusy,
    BoardRailFailed, GpioBusy, PmuRailFailed, CreateFailed, Activity
};

using Decision = fsm::Decision<State, Reason>;
using Machine = fsm::Machine<State, Event, Reason>;
using Snapshot = fsm::Snapshot<State, Event, Reason>;

// The coordinator supplies guard facts and action results in execution order.
// Successful EnterB commits the network stop. Successful EnterC commits deep
// sleep. RestoreResult and WorkerStartResult include unsuccessful attempts.
struct Rule {
    Reason reason = Reason::None;

    constexpr Decision operator()(State state, Event event) const noexcept
    {
        const bool active = state == State::Awake || state == State::Starting;
        switch (event) {
        case Event::SleepCheck:
            if (active && reason == Reason::SettingsBusy)
                return Decision::defer(reason);
            break;
        case Event::EnterA:
        case Event::EnterB:
            if (!active)
                break;
            if (reason == Reason::None)
                return Decision::transition(event == Event::EnterA ? State::ParkedA : State::SleepingB, reason);
            if (reason == Reason::BatteryCut || reason == Reason::TxBusy || reason == Reason::Activity)
                return Decision::defer(reason);
            if (event == Event::EnterB) {
                switch (reason) {
                case Reason::PauseBusy:
                case Reason::SettingsBusy:
                case Reason::NetworkBusy:
                case Reason::SocketBusy:
                    return Decision::retry(reason);
                case Reason::ManualSuspend:
                    return Decision::defer(reason);
                case Reason::ConfigChanged:
                    return Decision::reject(reason);
                default:
                    break;
                }
            }
            break;
        case Event::EnterC:
            if (!active)
                break;
            // Deep sleep does not return on hardware.
            if (reason == Reason::None)
                return Decision::unchanged(reason);
            if (reason == Reason::PauseBusy || reason == Reason::SettingsBusy)
                return Decision::retry(reason);
            if (reason == Reason::TxBusy || reason == Reason::Activity)
                return Decision::defer(reason);
            if (reason == Reason::ConfigChanged)
                return Decision::reject(reason);
            break;
        case Event::WakeCheckA:
            if (state != State::ParkedA)
                break;
            if (reason == Reason::None)
                return Decision::transition(State::RestoreA, reason);
            if (reason == Reason::BatteryCut || reason == Reason::TxBusy)
                return Decision::defer(reason);
            break;
        case Event::ForceA:
            if (state == State::ParkedA && reason == Reason::None)
                return Decision::transition(State::RestoreA, reason);
            break;
        case Event::WakeB:
            if (state == State::SleepingB && reason == Reason::None)
                return Decision::transition(State::RestoreB, reason);
            break;
        case Event::RestoreResult:
            if (state != State::RestoreA && state != State::RestoreB)
                break;
            switch (reason) {
            case Reason::None:
                return Decision::transition(state == State::RestoreA ? State::Awake : State::Starting, reason);
            case Reason::BatteryCut:
                return Decision::defer(reason);
            case Reason::ClockBusy:
            case Reason::BoardRailFailed:
            case Reason::GpioBusy:
            case Reason::PmuRailFailed:
                return Decision::retry(reason);
            default:
                break;
            }
            break;
        case Event::WorkersMissing:
            if (active && reason == Reason::None)
                return Decision::transition(State::Starting, reason);
            break;
        case Event::WorkerStartResult:
            if (state != State::Starting)
                break;
            if (reason == Reason::None)
                return Decision::transition(State::Awake, reason);
            if (reason == Reason::CreateFailed)
                return Decision::retry(reason);
            break;
        case Event::Init:
            break;
        }
        return Decision::reject(Reason::InvalidTransition);
    }
};

// Owner-only: call synchronously on loopTask. External tasks need a separately
// synchronized copy before they can consume this snapshot.
Snapshot lifecycleSnapshot();

} // namespace fw::power
