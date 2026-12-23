#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "app/power_fsm.h"

using namespace fw::power;
using fw::fsm::Outcome;

struct Transition {
    State from;
    Event event;
    State to;
    Outcome outcome = Outcome::Changed;
};

void transitions()
{
    constexpr Transition accepted[] = {
        {State::Awake, Event::EnterA, State::ParkedA},
        {State::Starting, Event::EnterA, State::ParkedA},
        {State::Awake, Event::EnterB, State::SleepingB},
        {State::Starting, Event::EnterB, State::SleepingB},
        {State::Awake, Event::EnterC, State::Awake, Outcome::Unchanged},
        {State::Starting, Event::EnterC, State::Starting, Outcome::Unchanged},
        {State::Awake, Event::Shutdown, State::Awake, Outcome::Unchanged},
        {State::Starting, Event::Shutdown, State::Starting, Outcome::Unchanged},
        {State::ParkedA, Event::Shutdown, State::ParkedA, Outcome::Unchanged},
        {State::ParkedA, Event::WakeCheckA, State::RestoreA},
        {State::ParkedA, Event::ForceA, State::RestoreA},
        {State::SleepingB, Event::WakeB, State::RestoreB},
        {State::RestoreA, Event::RestoreResult, State::Awake},
        {State::RestoreB, Event::RestoreResult, State::Starting},
        {State::Awake, Event::WorkersMissing, State::Starting},
        {State::Starting, Event::WorkersMissing, State::Starting, Outcome::Unchanged},
        {State::Starting, Event::WorkerStartResult, State::Awake}
    };
    const State states[] = {State::Awake, State::ParkedA, State::SleepingB, State::RestoreA,
                            State::RestoreB, State::Starting};
    const Event events[] = {Event::Init, Event::SleepCheck, Event::EnterA, Event::EnterB,
                            Event::EnterC, Event::WakeCheckA, Event::ForceA, Event::WakeB,
                            Event::RestoreResult, Event::WorkersMissing, Event::WorkerStartResult, Event::Shutdown};
    for (State state : states) {
        for (Event event : events) {
            Machine machine(state, Event::Init, Reason::None, 5);
            State expectedState = state;
            Outcome expectedOutcome = Outcome::Rejected;
            for (const auto &row : accepted) {
                if (row.from == state && row.event == event) {
                    expectedState = row.to;
                    expectedOutcome = row.outcome;
                    break;
                }
            }
            assert(machine.dispatch(event, 10, Rule{Reason::None}) == expectedOutcome);
            const auto snap = machine.snapshot();
            assert(snap.state == expectedState && snap.lastEvent == event);
            assert(snap.lastOutcome == expectedOutcome && snap.retryCount == 0);
            assert(snap.reason == (expectedOutcome == Outcome::Rejected ? Reason::InvalidTransition : Reason::None));
            assert(snap.sinceMs == (expectedOutcome == Outcome::Changed ? 10u : 5u));
        }
    }
}

void blocked(State state, Event event, Reason reason, Outcome outcome)
{
    Machine machine(state, Event::Init, Reason::None, 50);
    for (uint32_t attempt = 1; attempt <= 3; ++attempt) {
        assert(machine.dispatch(event, 50 + attempt, Rule{reason}) == outcome);
        const auto snap = machine.snapshot();
        assert(snap.state == state && snap.lastEvent == event && snap.reason == reason);
        assert(snap.lastOutcome == outcome && snap.sinceMs == 50);
        assert(snap.retryCount == (outcome == Outcome::Retry ? attempt : 0));
    }
}

void guards()
{
    blocked(State::Awake, Event::SleepCheck, Reason::SettingsBusy, Outcome::Deferred);
    blocked(State::Starting, Event::SleepCheck, Reason::SettingsBusy, Outcome::Deferred);
    for (State state : {State::Awake, State::Starting}) {
        for (Event event : {Event::EnterA, Event::EnterB}) {
            blocked(state, event, Reason::BatteryCut, Outcome::Deferred);
            blocked(state, event, Reason::TxBusy, Outcome::Deferred);
            blocked(state, event, Reason::Activity, Outcome::Deferred);
            blocked(state, event, Reason::SensorBusy, Outcome::Deferred);
            blocked(state, event, Reason::I2cBusy, Outcome::Deferred);
            blocked(state, event, Reason::PmuUnavailable, Outcome::Deferred);
            blocked(state, event, Reason::RadioBusy, Outcome::Deferred);
        }
        blocked(state, Event::EnterA, Reason::SettingsBusy, Outcome::Deferred);
        blocked(state, Event::EnterA, Reason::ConfigChanged, Outcome::Rejected);
        blocked(state, Event::EnterB, Reason::ManualSuspend, Outcome::Deferred);
        blocked(state, Event::EnterB, Reason::UsbHost, Outcome::Deferred);
        blocked(state, Event::EnterB, Reason::ConfigChanged, Outcome::Rejected);
        for (Reason reason : {Reason::PauseBusy, Reason::SettingsBusy, Reason::NetworkBusy, Reason::SocketBusy})
            blocked(state, Event::EnterB, reason, Outcome::Retry);
        for (Event event : {Event::EnterC, Event::Shutdown}) {
            blocked(state, event, Reason::TxBusy, Outcome::Deferred);
            blocked(state, event, Reason::PauseBusy, Outcome::Retry);
            blocked(state, event, Reason::SettingsBusy, Outcome::Retry);
            blocked(state, event, Reason::Activity, Outcome::Deferred);
            blocked(state, event, Reason::SensorBusy, Outcome::Deferred);
            blocked(state, event, Reason::I2cBusy, Outcome::Deferred);
            blocked(state, event, Reason::PmuUnavailable, Outcome::Deferred);
            blocked(state, event, Reason::RadioBusy, Outcome::Deferred);
            blocked(state, event, Reason::ConfigChanged, Outcome::Rejected);
        }
    }
    blocked(State::ParkedA, Event::Shutdown, Reason::RadioBusy, Outcome::Deferred);
    blocked(State::ParkedA, Event::WakeCheckA, Reason::BatteryCut, Outcome::Deferred);
    blocked(State::ParkedA, Event::WakeCheckA, Reason::TxBusy, Outcome::Deferred);
    for (State state : {State::RestoreA, State::RestoreB}) {
        blocked(state, Event::RestoreResult, Reason::BatteryCut, Outcome::Deferred);
        for (Reason reason : {Reason::ClockBusy, Reason::BoardRailFailed, Reason::GpioBusy, Reason::PmuRailFailed, Reason::I2cResumeFailed})
            blocked(state, Event::RestoreResult, reason, Outcome::Retry);
    }
    blocked(State::Starting, Event::WorkerStartResult, Reason::CreateFailed, Outcome::Retry);
}

void invalidAdmission()
{
    // Neither an admission request nor a late action result can leave a
    // parked, sleeping or restoring state through EnterB or EnterC.
    const State states[] = {State::ParkedA, State::SleepingB, State::RestoreA, State::RestoreB};
    const Reason reasons[] = {
        Reason::None, Reason::BatteryCut, Reason::SettingsBusy, Reason::TxBusy,
        Reason::PauseBusy, Reason::ConfigChanged, Reason::NetworkBusy,
        Reason::ManualSuspend, Reason::SocketBusy, Reason::Activity, Reason::UsbHost
    };
    for (State state : states) {
        Machine machine(state, Event::Init, Reason::None, 5);
        for (Event event : {Event::EnterB, Event::EnterC}) {
            for (Reason reason : reasons) {
                assert(machine.dispatch(event, 20, Rule{reason}) == Outcome::Rejected);
                const auto snap = machine.snapshot();
                assert(snap.state == state && snap.sinceMs == 5 && snap.retryCount == 0);
                assert(snap.reason == Reason::InvalidTransition);
            }
        }
    }
}

void partialPowerCut()
{
    for (Reason reason : {Reason::BoardRailFailed, Reason::PmuRailFailed}) {
        Machine a(State::ParkedA, Event::EnterA, Reason::None, 0);
        Machine b(State::SleepingB, Event::EnterB, Reason::None, 0);
        assert(a.dispatch(Event::ForceA, 10, Rule{reason}) == Outcome::Changed);
        assert(a.state() == State::RestoreA && a.snapshot().reason == reason);
        assert(b.dispatch(Event::WakeB, 10, Rule{reason}) == Outcome::Changed);
        assert(b.state() == State::RestoreB && b.snapshot().reason == reason);
    }
    for (Event event : {Event::EnterC, Event::Shutdown}) {
        Machine c(State::Awake, Event::Init, Reason::None, 0);
        assert(c.dispatch(event, 10, Rule{Reason::BoardRailFailed}) == Outcome::Changed);
        assert(c.state() == State::RestoreA);
    }
    Machine c(State::Awake, Event::EnterC, Reason::None, 0);
    assert(c.dispatch(Event::EnterC, 10, Rule{Reason::PmuRailFailed}) == Outcome::Unchanged);
    assert(c.snapshot().reason == Reason::PmuRailFailed);
}

void retrySequence()
{
    Machine first(State::SleepingB, Event::EnterB, Reason::None, 1);
    Machine second(State::ParkedA, Event::EnterA, Reason::None, 2);
    assert(first.dispatch(Event::WakeB, 3, Rule{Reason::None}) == Outcome::Changed);
    assert(first.dispatch(Event::RestoreResult, 4, Rule{Reason::ClockBusy}) == Outcome::Retry);
    assert(first.dispatch(Event::WakeB, 5, Rule{Reason::None}) == Outcome::Rejected);
    assert(first.snapshot().retryCount == 1 && first.snapshot().sinceMs == 3);
    assert(first.dispatch(Event::RestoreResult, 6, Rule{Reason::GpioBusy}) == Outcome::Retry);
    assert(first.snapshot().retryCount == 2 && first.snapshot().sinceMs == 3);
    assert(first.dispatch(Event::RestoreResult, 7, Rule{Reason::None}) == Outcome::Changed);
    assert(first.state() == State::Starting && first.snapshot().retryCount == 0);
    assert(first.dispatch(Event::WorkerStartResult, 8, Rule{Reason::CreateFailed}) == Outcome::Retry);
    assert(first.dispatch(Event::WorkerStartResult, 9, Rule{Reason::None}) == Outcome::Changed);
    assert(first.state() == State::Awake && first.snapshot().retryCount == 0);
    assert(second.state() == State::ParkedA && second.snapshot().sinceMs == 2);
    assert(second.dispatch(Event::ForceA, 10, Rule{Reason::None}) == Outcome::Changed);
    assert(first.state() == State::Awake && first.snapshot().sinceMs == 9);
    assert(second.dispatch(Event::RestoreResult, 11, Rule{Reason::CreateFailed}) == Outcome::Rejected);
    assert(second.snapshot().reason == Reason::InvalidTransition);
    assert(second.dispatch(static_cast<Event>(255), 12, Rule{Reason::None}) == Outcome::Rejected);
    Machine invalid(static_cast<State>(255), Event::Init, Reason::None, 0);
    assert(invalid.dispatch(Event::EnterA, 13, Rule{Reason::None}) == Outcome::Rejected);
}

int main()
{
    transitions();
    guards();
    invalidAdmission();
    partialPowerCut();
    retrySequence();
    std::puts("Power FSM transitions, guards, retries and independent instances passed");
}
