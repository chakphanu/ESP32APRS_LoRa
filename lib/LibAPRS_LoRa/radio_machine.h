#pragma once

#include "../../include/core/fsm.h"
#include "radio_policy.h"
#include "radio_status.h"
#include <atomic>

// Lifecycle of one radio. LibAPRS owns one RadioMachine per radio and calls it
// only while holding radioMutex. next() picks the work of a poll pass from the
// observed facts. The adapter does that work and reports it as events.
namespace fw::radio {

enum class LinkEvent : uint8_t { Close, Arm, Pause, TxStart, TxEnd, Fail };
enum class LinkReason : uint8_t { Initial, Accepted, Refused };

enum class Step : uint8_t { None, Init, Check, Receive, Transmit, FinishTx, DropFrame };

// Observed by the adapter at the start of a pass.
struct LinkFacts {
    bool enabled;
    bool present;     // A HAL object exists.
    bool frameReady;  // RadioRx published a complete frame.
    bool txQueued;
    bool txDone;      // Asynchronous TX only: the DIO ISR reported completion.
    bool useCad;
    uint32_t txQueuedMs; // When the queued packet was made.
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
    // True when a frame is on the air or about to be: next() would not drop it, and no
    // setup more than txSoonMs away keeps it back.
    bool txSoon(const LinkFacts &facts, uint32_t nowMs) const;
    // True when a radio that receives is due for a setup, as no frame came.
    bool listenWindowOver(uint32_t nowMs) const
    {
        return state() == LinkState::Listening && deadlinePassed(nowMs, setupDue_);
    }

    // Valid in every state. The caller must not close a radio that is on air.
    bool close(uint32_t nowMs) { return dispatch(LinkEvent::Close, nowMs); }
    bool arm(uint32_t nowMs, uint32_t windowMs);
    // Reports that the receiver is off. Transmit only when this returns true;
    // startTx() is then valid too. Otherwise rearm: that repairs the state from
    // Off and Paused. Transmitting ends only by endTx() or close().
    bool pause(uint32_t nowMs) { return dispatch(LinkEvent::Pause, nowMs); }
    // The radio cannot be used and the receiver is off. A radio that worked is
    // due for a setup at once, one whose setup failed after retryWaitMs().
    bool fail(uint32_t nowMs, int16_t code);
    // A radio that has failed is due for a setup now.
    void retryNow(uint32_t nowMs);
    // The last setup or use failed and the receiver has not run since, whatever the state.
    bool lost() const { return failure_ != 0; }
    // The chip has just shown that it receives.
    void checked(uint32_t nowMs) { checkDue_ = nowMs + rxCheckMs; }
    // Only reports an error of the driver: the radio goes on.
    void note(int16_t code);
    // For the scan itself, while Paused.
    CadGate &cadGate() { return gate_; }
    // Asked before a transmit and before the setup of a passed listen window. A new
    // receiver start ends its wait, and so does a pass with neither of them to do.
    RxHold &rxHold() { return rxHold_; }
    // Set by every setup: the code that refused the TX power, or 0. After a refusal
    // frames to send are dropped, everything else goes on.
    void setReceiveOnly(int16_t refusal);
    // The radio is disabled: no earlier error is left to show.
    void switchedOff();
    bool startTx(uint32_t nowMs);
    // The chip has started an asynchronous transmit. next() ends it when it is done, or
    // after limitMs. Without this call it ends at once.
    void onAir(uint32_t nowMs, uint32_t limitMs) { txDue_ = nowMs + limitMs; }
    bool endTx(uint32_t nowMs) { return dispatch(LinkEvent::TxEnd, nowMs); }

    // Refusals not reported yet.
    const Refusals &refusals() const { return refusals_; }
    // These hand them over for one log line, or nothing while the limit holds.
    Refusals takeRefusals(uint32_t nowMs);
    Failures takeFailures(uint32_t nowMs);

    // Any task, without the lock.
    RadioStatus status() const;

private:
    using Decision = fw::fsm::Decision<LinkState, LinkReason>;
    static Decision rule(LinkState state, LinkEvent event);
    bool dispatch(LinkEvent event, uint32_t nowMs, int16_t code = 0);
    void publish();

    fw::fsm::Machine<LinkState, LinkEvent, LinkReason> machine_{LinkState::Off, LinkEvent::Close, LinkReason::Initial, 0};
    CadGate gate_;
    RxHold rxHold_;
    int16_t powerRefusal_ = 0;
    int16_t failure_ = 0; // Of the last fail(), until the receiver runs again.
    std::atomic<uint32_t> published_{0}; // For status() alone. Zero is Off without a code.
    uint32_t txDue_ = 0; // Only while Transmitting.
    uint32_t checkDue_ = 0;
    uint8_t failedSetups_ = 0; // Since the receiver has run.
    uint32_t setupDue_ = 0; // End of the listen window, or the retry time when Failed.
    Refusals refusals_{};
    Failures failures_{};
    ReportLimit refusalLimit_, failureLimit_;
};

} // namespace fw::radio
