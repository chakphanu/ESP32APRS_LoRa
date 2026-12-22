#pragma once

#include "../../include/core/fsm.h"
#include "RadioPolicy.hpp"

// Lifecycle of one radio. LibAPRS owns one RadioMachine per radio and calls it
// only while holding radioMutex. next() picks the work of a poll pass from the
// observed facts. The adapter does that work and reports it as events.
namespace fw::radio {

// Paused: the receiver is disarmed and the poll owns the chip. A pass must
// not end in Paused; every path leaves it by arming, transmitting or closing.
enum class LinkState : uint8_t { Off, Listening, Waiting, Paused, Transmitting };
enum class LinkEvent : uint8_t { Close, Arm, Pause, TxStart, TxEnd };
enum class LinkReason : uint8_t { Initial, Accepted, ChannelBusy, TxDone, TxFailed, TxTimeout, OnAir, WrongState };

enum class Step : uint8_t { None, Init, Receive, Transmit, FinishTx, DropFrame };

// Differences between RF1 and RF2 that exist today.
struct LinkRules {
    bool watchdog;       // Re-create the radio when nothing was received.
    bool scanEveryPass;  // Pause and rearm on each pass of a CAD backoff.
    bool dropWhenOff;    // Discard the queued frame while disabled.
};

// Observed by the adapter at the start of a pass.
struct LinkFacts {
    bool enabled;
    bool present;     // A HAL object exists.
    bool frameReady;  // RadioRx published a complete frame.
    bool txQueued;
    bool txDone;      // Asynchronous TX only: the DIO ISR reported completion.
    bool useCad;
};

// Events that a machine refused. A refusal means that the adapter and the
// machine disagree about the radio.
struct Refusals {
    uint16_t count;  // Zero when there is nothing to report.
    LinkEvent event; // The last refused event and the state that refused it.
    LinkState state;
};
inline constexpr uint32_t refusalReportMs = 60000;

class RadioMachine {
public:
    constexpr explicit RadioMachine(LinkRules rules) : rules_(rules) {}

    LinkState state() const { return machine_.state(); }
    auto snapshot() const { return machine_.snapshot(); }

    Step next(const LinkFacts &facts, uint32_t nowMs);

    // Valid in every state. The caller must not close a radio that is on air.
    bool close(uint32_t nowMs) { return dispatch(LinkEvent::Close, nowMs); }
    bool arm(uint32_t nowMs, uint32_t windowMs);
    // Reports that the receiver is off. Transmit only when this returns true;
    // startTx() is then valid too. Otherwise rearm: that repairs the state from
    // Off and Paused. Transmitting ends only by endTx() or close().
    bool pause(uint32_t nowMs) { return dispatch(LinkEvent::Pause, nowMs); }
    // For the scan itself, while Paused. arm() reads the result.
    CadGate &cadGate() { return gate_; }
    bool startTx(uint32_t nowMs) { return dispatch(LinkEvent::TxStart, nowMs); }
    bool endTx(LinkReason result, uint32_t nowMs) { return dispatch(LinkEvent::TxEnd, nowMs, result); }

    // Refusals not reported yet.
    const Refusals &refusals() const { return refusals_; }
    // Hands them over for one log line, at most once per refusalReportMs.
    Refusals takeRefusals(uint32_t nowMs);

private:
    using Decision = fw::fsm::Decision<LinkState, LinkReason>;
    Decision rule(LinkState state, LinkEvent event, LinkReason reason) const;
    bool dispatch(LinkEvent event, uint32_t nowMs, LinkReason reason = LinkReason::Accepted);

    fw::fsm::Machine<LinkState, LinkEvent, LinkReason> machine_{LinkState::Off, LinkEvent::Close, LinkReason::Initial, 0};
    CadGate gate_;
    uint32_t listenUntil_ = 0;
    LinkRules rules_;
    Refusals refusals_{};
    uint32_t reportedMs_ = 0;
    bool reported_ = false;
};

} // namespace fw::radio
