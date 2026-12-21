#pragma once

#include <cstdint>
#include <type_traits>

namespace fw::fsm {

enum class Outcome : uint8_t { Changed, Unchanged, Rejected, Deferred, Retry, Reentrant };

// A domain rule evaluates its guards and returns one decision. Only a
// transition to a different state can invoke hooks or update sinceMs.
template <typename State, typename Reason>
class Decision {
public:
    static constexpr Decision transition(State next, Reason reason) noexcept
    {
        return {Outcome::Changed, next, reason};
    }

    static constexpr Decision unchanged(Reason reason) noexcept
    {
        return {Outcome::Unchanged, State{}, reason};
    }

    static constexpr Decision reject(Reason reason) noexcept
    {
        return {Outcome::Rejected, State{}, reason};
    }

    static constexpr Decision defer(Reason reason) noexcept
    {
        return {Outcome::Deferred, State{}, reason};
    }

    static constexpr Decision retry(Reason reason) noexcept
    {
        return {Outcome::Retry, State{}, reason};
    }

    constexpr Outcome outcome() const noexcept { return outcome_; }
    constexpr State target() const noexcept { return target_; }
    constexpr Reason reason() const noexcept { return reason_; }

private:
    constexpr Decision(Outcome outcome, State target, Reason reason) noexcept
        : outcome_(outcome), target_(target), reason_(reason) {}

    Outcome outcome_;
    State target_;
    Reason reason_;
};

template <typename State, typename Event, typename Reason>
struct Snapshot {
    State state;
    Event lastEvent;
    Reason reason;
    Outcome lastOutcome;
    uint32_t sinceMs;
    uint16_t retryCount;
};

struct NoHook {
    template <typename State, typename Event>
    constexpr void operator()(State, State, Event) const noexcept {}
};

// The owner serializes dispatch and observation and supplies time in ms.
// The rule and optional hooks are synchronous, non-blocking and non-throwing.
// Report fallible actions as later outcome events. Callbacks are never retained.
template <typename State, typename Event, typename Reason>
class Machine {
    static_assert(std::is_enum_v<State> && !std::is_convertible_v<State, int>, "State must be a scoped enum");
    static_assert(std::is_enum_v<Event> && !std::is_convertible_v<Event, int>, "Event must be a scoped enum");
    static_assert(std::is_enum_v<Reason> && !std::is_convertible_v<Reason, int>, "Reason must be a scoped enum");

public:
    constexpr Machine(State initial, Event initialEvent, Reason initialReason, uint32_t nowMs) noexcept
        : snapshot_{initial, initialEvent, initialReason, Outcome::Unchanged, nowMs, 0} {}

    Machine(const Machine &) = delete;
    Machine &operator=(const Machine &) = delete;

    constexpr State state() const noexcept { return snapshot_.state; }
    constexpr Snapshot<State, Event, Reason> snapshot() const noexcept { return snapshot_; }

    // The rule sees the current state. Exit observes the previous snapshot;
    // entry observes the committed one. All other outcomes preserve state and
    // sinceMs. Retry increments a saturating count since entry to this state.
    // Recursive dispatch returns Reentrant without changing the snapshot.
    template <typename Rule, typename Exit = NoHook, typename Entry = NoHook>
    Outcome dispatch(const Event event, uint32_t nowMs, Rule &&rule,
                     Exit &&onExit = {}, Entry &&onEntry = {}) noexcept
    {
        if (dispatching_)
            return Outcome::Reentrant;
        dispatching_ = true;
        const State old = snapshot_.state;
        const Decision<State, Reason> decision = rule(old, event);
        const State next = decision.target();
        Outcome outcome = decision.outcome();
        if (outcome == Outcome::Changed && next == old)
            outcome = Outcome::Unchanged;

        if (outcome == Outcome::Changed) {
            onExit(old, next, event);
            snapshot_.state = next;
            snapshot_.sinceMs = nowMs;
            snapshot_.retryCount = 0;
        } else if (outcome == Outcome::Retry && snapshot_.retryCount < UINT16_MAX) {
            ++snapshot_.retryCount;
        }
        snapshot_.lastEvent = event;
        snapshot_.reason = decision.reason();
        snapshot_.lastOutcome = outcome;
        if (outcome == Outcome::Changed)
            onEntry(old, next, event);
        dispatching_ = false;
        return outcome;
    }

private:
    Snapshot<State, Event, Reason> snapshot_;
    bool dispatching_ = false;
};

} // namespace fw::fsm
