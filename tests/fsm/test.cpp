#include "core/fsm.h"
#include "save_slot.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <type_traits>

namespace {

using fw::fsm::Outcome;

enum class PowerState : uint8_t { Awake, Parked, Restoring, Starting };
enum class PowerEvent : uint8_t { Boot, Sleep, Wake, RailsReady, RailsFailed, TasksReady, TasksFailed, Tick };
enum class PowerReason : uint8_t { None, RadioBusy, LowBattery, RailsUnavailable, TasksUnavailable, InvalidEvent };
using PowerMachine = fw::fsm::Machine<PowerState, PowerEvent, PowerReason>;
using PowerDecision = fw::fsm::Decision<PowerState, PowerReason>;

struct PowerRule {
    bool radioIdle = true;
    bool batteryOk = true;

    PowerDecision operator()(PowerState state, PowerEvent event) const
    {
        if (event == PowerEvent::Tick)
            return PowerDecision::unchanged(PowerReason::None);
        switch (state) {
        case PowerState::Awake:
            if (event == PowerEvent::Sleep) {
                if (!radioIdle)
                    return PowerDecision::reject(PowerReason::RadioBusy);
                return PowerDecision::transition(PowerState::Parked, PowerReason::None);
            }
            break;
        case PowerState::Parked:
            if (event == PowerEvent::Wake) {
                if (!batteryOk)
                    return PowerDecision::defer(PowerReason::LowBattery);
                return PowerDecision::transition(PowerState::Restoring, PowerReason::None);
            }
            break;
        case PowerState::Restoring:
            if (event == PowerEvent::RailsFailed)
                return PowerDecision::retry(PowerReason::RailsUnavailable);
            if (event == PowerEvent::RailsReady)
                return PowerDecision::transition(PowerState::Starting, PowerReason::None);
            break;
        case PowerState::Starting:
            if (event == PowerEvent::TasksFailed)
                return PowerDecision::retry(PowerReason::TasksUnavailable);
            if (event == PowerEvent::TasksReady)
                return PowerDecision::transition(PowerState::Awake, PowerReason::None);
            break;
        }
        return PowerDecision::reject(PowerReason::InvalidEvent);
    }
};

PowerMachine makePower(uint32_t now = 0)
{
    return PowerMachine(PowerState::Awake, PowerEvent::Boot, PowerReason::None, now);
}

void testHookOrder()
{
    auto machine = makePower(10);
    unsigned order = 0;
    auto rule = [&](PowerState state, PowerEvent event) {
        assert(++order == 1);
        assert(state == PowerState::Awake && event == PowerEvent::Sleep);
        assert(machine.state() == PowerState::Awake);
        return PowerDecision::transition(PowerState::Parked, PowerReason::None);
    };
    auto exit = [&](PowerState old, PowerState next, PowerEvent event) {
        assert(++order == 2);
        assert(old == PowerState::Awake && next == PowerState::Parked && event == PowerEvent::Sleep);
        const auto before = machine.snapshot();
        assert(before.state == old && before.sinceMs == 10);
        assert(before.lastEvent == PowerEvent::Boot && before.reason == PowerReason::None);
        assert(before.lastOutcome == Outcome::Unchanged);
    };
    auto entry = [&](PowerState old, PowerState next, PowerEvent event) {
        assert(++order == 3);
        const auto after = machine.snapshot();
        assert(old == PowerState::Awake && next == PowerState::Parked && event == PowerEvent::Sleep);
        assert(after.state == next && after.sinceMs == 20);
        assert(after.lastEvent == event && after.lastOutcome == Outcome::Changed && after.retryCount == 0);
    };
    assert(machine.dispatch(PowerEvent::Sleep, 20, rule, exit, entry) == Outcome::Changed);
    assert(order == 3 && machine.state() == PowerState::Parked);
}

void testReadOnlyCallbackInputs()
{
    auto machine = makePower();
    auto rule = [](auto &state, auto &event) {
        static_assert(std::is_const_v<std::remove_reference_t<decltype(state)>>);
        static_assert(std::is_const_v<std::remove_reference_t<decltype(event)>>);
        return PowerRule{}(state, event);
    };
    auto hook = [](auto &old, auto &next, auto &event) {
        static_assert(std::is_const_v<std::remove_reference_t<decltype(old)>>);
        static_assert(std::is_const_v<std::remove_reference_t<decltype(next)>>);
        static_assert(std::is_const_v<std::remove_reference_t<decltype(event)>>);
        assert(old == PowerState::Awake && next == PowerState::Parked && event == PowerEvent::Sleep);
    };
    assert(machine.dispatch(PowerEvent::Sleep, 1, rule, hook, hook) == Outcome::Changed);
    assert(machine.snapshot().lastEvent == PowerEvent::Sleep);
}

void testNoChangeAndGuards()
{
    auto machine = makePower(10);
    auto unexpected = [](PowerState, PowerState, PowerEvent) { assert(false); };
    PowerRule rule{false, true};
    assert(machine.dispatch(PowerEvent::Sleep, 11, rule, unexpected, unexpected) == Outcome::Rejected);
    auto after = machine.snapshot();
    assert(after.state == PowerState::Awake && after.sinceMs == 10 && after.retryCount == 0);
    assert(after.lastEvent == PowerEvent::Sleep && after.reason == PowerReason::RadioBusy);
    assert(after.lastOutcome == Outcome::Rejected);
    assert(machine.dispatch(PowerEvent::Tick, 12, rule, unexpected, unexpected) == Outcome::Unchanged);
    after = machine.snapshot();
    assert(after.state == PowerState::Awake && after.sinceMs == 10);
    assert(after.lastEvent == PowerEvent::Tick && after.reason == PowerReason::None);
    assert(after.lastOutcome == Outcome::Unchanged);
    auto sameState = [](PowerState state, PowerEvent) {
        return PowerDecision::transition(state, PowerReason::None);
    };
    assert(machine.dispatch(PowerEvent::Sleep, 13, sameState, unexpected, unexpected) == Outcome::Unchanged);
    assert(machine.snapshot().sinceMs == 10);

    rule.radioIdle = true;
    unsigned exits = 0, entries = 0;
    assert(machine.dispatch(PowerEvent::Sleep, 14, rule,
                            [&](PowerState, PowerState, PowerEvent) { ++exits; }) == Outcome::Changed);
    rule.batteryOk = false;
    assert(machine.dispatch(PowerEvent::Wake, 15, rule, unexpected, unexpected) == Outcome::Deferred);
    after = machine.snapshot();
    assert(after.state == PowerState::Parked && after.sinceMs == 14 && after.retryCount == 0);
    assert(after.lastEvent == PowerEvent::Wake && after.reason == PowerReason::LowBattery);
    assert(after.lastOutcome == Outcome::Deferred);
    rule.batteryOk = true;
    assert(machine.dispatch(PowerEvent::Wake, 16, rule, fw::fsm::NoHook{},
                            [&](PowerState, PowerState, PowerEvent) { ++entries; }) == Outcome::Changed);
    assert(exits == 1 && entries == 1);
    assert(machine.state() == PowerState::Restoring);
}

void testRetryAndTimestampWrap()
{
    constexpr uint32_t beforeWrap = std::numeric_limits<uint32_t>::max() - 3;
    auto machine = makePower(beforeWrap - 1);
    const PowerRule rule;
    assert(machine.dispatch(PowerEvent::Sleep, beforeWrap, rule) == Outcome::Changed);
    assert(machine.dispatch(PowerEvent::Tick, 2, rule) == Outcome::Unchanged);
    assert(uint32_t(2 - machine.snapshot().sinceMs) == 6);
    assert(machine.dispatch(PowerEvent::Wake, 3, rule) == Outcome::Changed);
    assert(machine.snapshot().sinceMs == 3);

    unsigned calls = 0;
    auto hook = [&](PowerState, PowerState, PowerEvent) { ++calls; };
    assert(machine.dispatch(PowerEvent::RailsFailed, 4, rule, hook, hook) == Outcome::Retry);
    auto after = machine.snapshot();
    assert(after.state == PowerState::Restoring && after.sinceMs == 3 && after.retryCount == 1);
    assert(after.lastEvent == PowerEvent::RailsFailed && after.reason == PowerReason::RailsUnavailable);
    assert(after.lastOutcome == Outcome::Retry && calls == 0);
    auto defer = [](PowerState, PowerEvent) { return PowerDecision::defer(PowerReason::LowBattery); };
    assert(machine.dispatch(PowerEvent::Tick, 5, defer) == Outcome::Deferred);
    assert(machine.dispatch(PowerEvent::Tick, 6, rule) == Outcome::Unchanged);
    assert(machine.dispatch(PowerEvent::TasksReady, 7, rule) == Outcome::Rejected);
    assert(machine.snapshot().retryCount == 1);
    auto sameState = [](PowerState state, PowerEvent) {
        return PowerDecision::transition(state, PowerReason::None);
    };
    assert(machine.dispatch(PowerEvent::Tick, 8, sameState) == Outcome::Unchanged);
    assert(machine.snapshot().retryCount == 1);

    constexpr uint32_t maxRetries = std::numeric_limits<uint16_t>::max();
    for (uint32_t i = 1; i < maxRetries + 2; ++i) {
        assert(machine.dispatch(PowerEvent::RailsFailed, 8 + i, rule, hook, hook) == Outcome::Retry);
        const uint32_t expected = i >= maxRetries ? maxRetries : i + 1;
        assert(machine.snapshot().retryCount == expected);
    }
    assert(machine.snapshot().sinceMs == 3 && calls == 0);
    assert(machine.dispatch(PowerEvent::RailsReady, 70000, rule, hook, hook) == Outcome::Changed);
    after = machine.snapshot();
    assert(after.state == PowerState::Starting && after.sinceMs == 70000 && after.retryCount == 0);
    assert(calls == 2);
    assert(machine.dispatch(PowerEvent::TasksFailed, 70001, rule) == Outcome::Retry);
    assert(machine.snapshot().retryCount == 1);
    assert(machine.dispatch(PowerEvent::TasksReady, 70002, rule) == Outcome::Changed);
    assert(machine.state() == PowerState::Awake && machine.snapshot().retryCount == 0);
}

void testRecursiveDispatchAndIndependentInstances()
{
    auto first = makePower(10);
    auto second = makePower(11);
    auto never = [](PowerState, PowerEvent) {
        assert(false);
        return PowerDecision::reject(PowerReason::InvalidEvent);
    };
    auto nested = [&] {
        const auto before = first.snapshot();
        assert(first.dispatch(PowerEvent::Wake, 99, never) == Outcome::Reentrant);
        auto after = first.snapshot();
        assert(before.state == after.state && before.sinceMs == after.sinceMs);
        assert(before.lastEvent == after.lastEvent && before.reason == after.reason);
        assert(before.retryCount == after.retryCount && before.lastOutcome == after.lastOutcome);
    };
    auto outerRule = [&](PowerState state, PowerEvent event) {
        assert(state == PowerState::Awake && event == PowerEvent::Sleep);
        nested();
        return PowerRule{}(state, event);
    };
    auto exit = [&](PowerState, PowerState, PowerEvent) {
        nested();
        assert(second.dispatch(PowerEvent::Sleep, 21, PowerRule{}) == Outcome::Changed);
    };
    auto entry = [&](PowerState, PowerState, PowerEvent) { nested(); };
    assert(first.dispatch(PowerEvent::Sleep, 20, outerRule, exit, entry) == Outcome::Changed);
    assert(first.state() == PowerState::Parked && second.state() == PowerState::Parked);
    assert(first.dispatch(PowerEvent::Wake, 22, PowerRule{}) == Outcome::Changed);
    assert(first.state() == PowerState::Restoring && second.state() == PowerState::Parked);
    assert(first.snapshot().sinceMs == 22 && second.snapshot().sinceMs == 21);
}

void testSnapshotLifetime()
{
    using Snapshot = decltype(makePower().snapshot());
    static_assert(std::is_trivially_copyable_v<Snapshot>);
    static_assert(!std::is_copy_constructible_v<PowerMachine>);
    static_assert(!std::is_move_assignable_v<PowerMachine>);
    const Snapshot retained = [] {
        auto machine = makePower(10);
        assert(machine.dispatch(PowerEvent::Sleep, 20, PowerRule{}) == Outcome::Changed);
        const auto copy = machine.snapshot();
        assert(machine.dispatch(PowerEvent::Wake, 30, PowerRule{}) == Outcome::Changed);
        assert(copy.state == PowerState::Parked && copy.sinceMs == 20);
        return copy;
    }();
    assert(retained.state == PowerState::Parked && retained.sinceMs == 20);
    assert(retained.lastEvent == PowerEvent::Sleep && retained.reason == PowerReason::None);
    assert(retained.lastOutcome == Outcome::Changed && retained.retryCount == 0);
}

enum class SaveState : uint8_t { Idle, Pending, Claimed, Completed, Paused };
enum class SaveEvent : uint8_t { Submit, Claim, Complete, Collect, Cancel, Pause, Resume };
enum class SaveReason : uint8_t { None, InvalidState, StaleTicket };
using SaveDecision = fw::fsm::Decision<SaveState, SaveReason>;
using SaveMachine = fw::fsm::Machine<SaveState, SaveEvent, SaveReason>;

SaveDecision saveRule(SaveState state, SaveEvent event, bool ticketMatches = true)
{
    switch (state) {
    case SaveState::Idle:
        if (event == SaveEvent::Submit) return SaveDecision::transition(SaveState::Pending, SaveReason::None);
        if (event == SaveEvent::Pause) return SaveDecision::transition(SaveState::Paused, SaveReason::None);
        break;
    case SaveState::Pending:
        if (event == SaveEvent::Claim) return SaveDecision::transition(SaveState::Claimed, SaveReason::None);
        if (event == SaveEvent::Cancel) {
            if (!ticketMatches) return SaveDecision::reject(SaveReason::StaleTicket);
            return SaveDecision::transition(SaveState::Idle, SaveReason::None);
        }
        break;
    case SaveState::Claimed:
        if (event == SaveEvent::Complete) {
            if (!ticketMatches) return SaveDecision::reject(SaveReason::StaleTicket);
            return SaveDecision::transition(SaveState::Completed, SaveReason::None);
        }
        break;
    case SaveState::Completed:
        if (event == SaveEvent::Collect) {
            if (!ticketMatches) return SaveDecision::reject(SaveReason::StaleTicket);
            return SaveDecision::transition(SaveState::Idle, SaveReason::None);
        }
        break;
    case SaveState::Paused:
        if (event == SaveEvent::Resume) return SaveDecision::transition(SaveState::Idle, SaveReason::None);
        break;
    }
    return SaveDecision::reject(SaveReason::InvalidState);
}

// Compare the helper against SaveSlot through its public API. A probe of all
// events after a step distinguishes each of its five otherwise private states.
struct SaveFixture {
    SaveMachine machine{SaveState::Idle, SaveEvent::Submit, SaveReason::None, 0};
    fw::settings::SaveSlot<int> production;
    fw::settings::SaveSlot<int>::Ticket ticket = 0;
    uint32_t now = 0;

    bool callProduction(SaveEvent event, bool ticketMatches)
    {
        const auto requested = ticketMatches ? ticket : ticket + 1;
        switch (event) {
        case SaveEvent::Submit: {
            const auto submitted = production.submit(42);
            if (submitted) ticket = submitted;
            return submitted != 0;
        }
        case SaveEvent::Claim: {
            fw::settings::SaveSlot<int>::Ticket claimed = 0;
            const auto *value = production.claim(claimed);
            if (value) assert(*value == 42 && claimed == ticket);
            else assert(claimed == 0);
            return value != nullptr;
        }
        case SaveEvent::Complete: return production.complete(requested, true);
        case SaveEvent::Collect: {
            bool saved = false;
            bool accepted = production.collect(requested, saved);
            assert(saved == accepted);
            return accepted;
        }
        case SaveEvent::Cancel: return production.cancel(requested);
        case SaveEvent::Pause: return production.pauseIfIdle();
        case SaveEvent::Resume: return production.resume();
        }
        return false;
    }

    Outcome step(SaveEvent event, bool ticketMatches = true)
    {
        const bool accepted = callProduction(event, ticketMatches);
        const auto outcome = machine.dispatch(event, ++now, [&](SaveState state, SaveEvent actual) {
            return saveRule(state, actual, ticketMatches);
        });
        assert(outcome == (accepted ? Outcome::Changed : Outcome::Rejected));
        return outcome;
    }

    void reach(SaveState state)
    {
        switch (state) {
        case SaveState::Idle: break;
        case SaveState::Pending: step(SaveEvent::Submit); break;
        case SaveState::Claimed: step(SaveEvent::Submit); step(SaveEvent::Claim); break;
        case SaveState::Completed: step(SaveEvent::Submit); step(SaveEvent::Claim); step(SaveEvent::Complete); break;
        case SaveState::Paused: step(SaveEvent::Pause); break;
        }
        assert(machine.state() == state);
    }
};

void testSaveSlotGraph()
{
    constexpr SaveState expected[5][7] = {
        {SaveState::Pending, SaveState::Idle, SaveState::Idle, SaveState::Idle, SaveState::Idle, SaveState::Paused, SaveState::Idle},
        {SaveState::Pending, SaveState::Claimed, SaveState::Pending, SaveState::Pending, SaveState::Idle, SaveState::Pending, SaveState::Pending},
        {SaveState::Claimed, SaveState::Claimed, SaveState::Completed, SaveState::Claimed, SaveState::Claimed, SaveState::Claimed, SaveState::Claimed},
        {SaveState::Completed, SaveState::Completed, SaveState::Completed, SaveState::Idle, SaveState::Completed, SaveState::Completed, SaveState::Completed},
        {SaveState::Paused, SaveState::Paused, SaveState::Paused, SaveState::Paused, SaveState::Paused, SaveState::Paused, SaveState::Idle}
    };
    for (unsigned s = 0; s < 5; ++s) {
        for (unsigned e = 0; e < 7; ++e) {
            for (unsigned probe = 0; probe < 7; ++probe) {
                SaveFixture fixture;
                fixture.reach(static_cast<SaveState>(s));
                fixture.step(static_cast<SaveEvent>(e));
                assert(fixture.machine.state() == expected[s][e]);
                fixture.step(static_cast<SaveEvent>(probe));
            }
        }
    }
    SaveFixture fixture;
    fixture.reach(SaveState::Pending);
    assert(fixture.step(SaveEvent::Cancel, false) == Outcome::Rejected);
    assert(fixture.machine.state() == SaveState::Pending);
    assert(fixture.machine.snapshot().reason == SaveReason::StaleTicket);
    fixture.step(SaveEvent::Claim);
    assert(fixture.step(SaveEvent::Complete, false) == Outcome::Rejected);
    assert(fixture.machine.state() == SaveState::Claimed);
    fixture.step(SaveEvent::Complete);
    assert(fixture.step(SaveEvent::Collect, false) == Outcome::Rejected);
    assert(fixture.machine.state() == SaveState::Completed);
    fixture.step(SaveEvent::Collect);
    assert(fixture.machine.state() == SaveState::Idle);
}

} // namespace

int main()
{
    testHookOrder();
    testReadOnlyCallbackInputs();
    testNoChangeAndGuards();
    testRetryAndTimestampWrap();
    testRecursiveDispatchAndIndependentInstances();
    testSnapshotLifetime();
    testSaveSlotGraph();
    std::printf("FSM checks passed (machine %zu, snapshot %zu bytes)\n",
                sizeof(PowerMachine), sizeof(decltype(makePower().snapshot())));
}
