#pragma once

#include "../../include/core/fsm.h"
#include "RadioPolicy.hpp"

// Lifecycle of one radio. LibAPRS owns one RadioMachine per radio and calls it
// only while holding radioMutex. next() picks the work of a poll pass from the
// observed facts. The adapter does that work and reports it as events.
namespace fw::radio {

// Paused: the receiver is disarmed and the poll owns the chip. A pass must
// not end in Paused; every path leaves it by arming, transmitting or closing.
// Failed: a driver exists, but its chip is lost or not completely set up. The
// radio neither receives nor transmits until a new setup succeeds.
// A frame held back by a CAD backoff is not a state: cadGate() knows it.
enum class LinkState : uint8_t { Off, Listening, Paused, Transmitting, Failed };
enum class LinkEvent : uint8_t { Close, Arm, Pause, TxStart, TxEnd, Fail };
enum class LinkReason : uint8_t { Initial, Accepted, Refused };

enum class Step : uint8_t { None, Init, Receive, Transmit, FinishTx, DropFrame };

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
// Calls of fail() and note() with the RadioLib code of the last one.
struct Failures {
    uint16_t count;
    int16_t code;
};
// Each kind of report is given at most once in this time.
inline constexpr uint32_t reportIntervalMs = 60000;

class ReportLimit {
public:
    // True when a report may be given now, which starts the next interval.
    bool allow(uint32_t nowMs);

private:
    uint32_t reportedMs_ = 0;
    bool reported_ = false;
};

class RadioMachine {
public:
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
    // The radio cannot be used and the receiver is off. A radio that worked is
    // due for a setup at once, one whose setup failed after initRetryMs.
    bool fail(uint32_t nowMs, int16_t code);
    // Only reports an error of the driver: the radio goes on.
    void note(int16_t code);
    // For the scan itself, while Paused.
    CadGate &cadGate() { return gate_; }
    // Set by every setup: true when the chip has no TX power that may be used.
    // Frames to send are then dropped, everything else goes on.
    void setReceiveOnly(bool on) { receiveOnly_ = on; }
    bool startTx(uint32_t nowMs) { return dispatch(LinkEvent::TxStart, nowMs); }
    bool endTx(uint32_t nowMs) { return dispatch(LinkEvent::TxEnd, nowMs); }

    // Refusals not reported yet.
    const Refusals &refusals() const { return refusals_; }
    // These hand them over for one log line, or nothing while the limit holds.
    Refusals takeRefusals(uint32_t nowMs);
    Failures takeFailures(uint32_t nowMs);

private:
    using Decision = fw::fsm::Decision<LinkState, LinkReason>;
    static Decision rule(LinkState state, LinkEvent event);
    bool dispatch(LinkEvent event, uint32_t nowMs);

    fw::fsm::Machine<LinkState, LinkEvent, LinkReason> machine_{LinkState::Off, LinkEvent::Close, LinkReason::Initial, 0};
    CadGate gate_;
    bool receiveOnly_ = false;
    uint32_t setupDue_ = 0; // End of the listen window, or the retry time when Failed.
    Refusals refusals_{};
    Failures failures_{};
    ReportLimit refusalLimit_, failureLimit_;
};

} // namespace fw::radio
