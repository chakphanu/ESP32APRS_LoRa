#include "radio_machine.h"

#include <utility>

namespace fw::radio {

static uint16_t saturatedNext(uint16_t count)
{
    return count < UINT16_MAX ? count + 1 : count;
}

bool ReportLimit::allow(uint32_t nowMs)
{
    if (reported_ && nowMs - reportedMs_ < reportIntervalMs)
        return false;
    reportedMs_ = nowMs;
    reported_ = true;
    return true;
}

Step RadioMachine::next(const LinkFacts &facts, uint32_t nowMs)
{
    if (!facts.txQueued && !listenWindowOver(nowMs))
        rxHold_.reset();
    if (state() == LinkState::Transmitting)
        return facts.txDone || deadlinePassed(nowMs, txDue_) ? Step::FinishTx : Step::None;
    // The setup of a disabled radio puts its chip to sleep and removes the driver.
    if (!facts.enabled && facts.present)
    {
        gate_.reset();
        return Step::Init;
    }
    if (facts.enabled && state() == LinkState::Off)
        return Step::Init;
    const bool failed = state() == LinkState::Failed;
    if (facts.txQueued && (!facts.enabled || (failed && powerRefusal_) || txExpired(nowMs, facts.txQueuedMs)))
    {
        gate_.reset();
        return Step::DropFrame;
    }
    if (!facts.enabled)
    {
        gate_.reset();
        return Step::None;
    }
    // The frame waits for the setup, and then for a free channel with a full wait.
    if (failed)
    {
        if (deadlinePassed(nowMs, setupDue_))
            return Step::Init;
        gate_.reset();
        return Step::None;
    }
    if (facts.frameReady)
        return Step::Receive;
    if (!facts.txQueued)
        return deadlinePassed(nowMs, setupDue_)   ? Step::Init
               : deadlinePassed(nowMs, checkDue_) ? Step::Check
                                                  : Step::None;
    if (powerRefusal_)
    {
        gate_.reset();
        return Step::DropFrame;
    }
    if (!facts.useCad)
        gate_.reset();
    else if (gate_.deferred(nowMs))
        return Step::None;
    return Step::Transmit;
}

bool RadioMachine::txSoon(const LinkFacts &facts, uint32_t nowMs) const
{
    if (state() == LinkState::Transmitting)
        return true;
    if (!facts.txQueued || !facts.enabled || txExpired(nowMs, facts.txQueuedMs))
        return false;
    // The setup of a radio that is Off comes first and may take the power.
    if (state() == LinkState::Off)
        return true;
    return !powerRefusal_ && (state() != LinkState::Failed || deadlinePassed(nowMs + txSoonMs, setupDue_));
}

void RadioMachine::retryNow(uint32_t nowMs)
{
    if (state() == LinkState::Failed)
        setupDue_ = nowMs;
}

bool RadioMachine::arm(uint32_t nowMs, uint32_t windowMs)
{
    if (!dispatch(LinkEvent::Arm, nowMs))
        return false;
    failedSetups_ = 0;
    rxHold_.reset();
    setupDue_ = nowMs + windowMs;
    checked(nowMs);
    return true;
}

bool RadioMachine::startTx(uint32_t nowMs)
{
    if (!dispatch(LinkEvent::TxStart, nowMs))
        return false;
    onAir(nowMs, 0);
    return true;
}

bool RadioMachine::fail(uint32_t nowMs, int16_t code)
{
    const bool worked = state() != LinkState::Off;
    if (!dispatch(LinkEvent::Fail, nowMs, code))
        return false;
    setupDue_ = nowMs;
    if (!worked)
    {
        setupDue_ += retryWaitMs(failedSetups_);
        if (failedSetups_ < UINT8_MAX)
            ++failedSetups_;
    }
    note(code);
    return true;
}

void RadioMachine::note(int16_t code)
{
    failures_ = {saturatedNext(failures_.count), code};
}

RadioMachine::Decision RadioMachine::rule(LinkState state, LinkEvent event)
{
    const auto to = [](LinkState next) { return Decision::transition(next, LinkReason::Accepted); };
    switch (event)
    {
    case LinkEvent::Close:
        // A new setup ends any state, also a transmit whose end was never reported.
        return to(LinkState::Off);
    case LinkEvent::Arm:
        if (state == LinkState::Off || state == LinkState::Paused)
            return to(LinkState::Listening);
        break;
    case LinkEvent::Pause:
        if (state == LinkState::Listening)
            return to(LinkState::Paused);
        break;
    case LinkEvent::TxStart:
        if (state == LinkState::Paused)
            return to(LinkState::Transmitting);
        break;
    case LinkEvent::TxEnd:
        if (state == LinkState::Transmitting)
            return to(LinkState::Paused);
        break;
    case LinkEvent::Fail:
        if (state == LinkState::Off || state == LinkState::Listening || state == LinkState::Paused)
            return to(LinkState::Failed);
        break;
    }
    return Decision::reject(LinkReason::Refused);
}

bool RadioMachine::dispatch(LinkEvent event, uint32_t nowMs, int16_t code)
{
    const auto outcome = machine_.dispatch(event, nowMs, rule);
    if (outcome != fw::fsm::Outcome::Rejected)
    {
        if (event == LinkEvent::Fail || event == LinkEvent::Arm)
            failure_ = code;
        publish();
        return true;
    }
    refusals_ = {saturatedNext(refusals_.count), event, state()};
    return false;
}

void RadioMachine::setReceiveOnly(int16_t refusal)
{
    powerRefusal_ = refusal;
    publish();
}

void RadioMachine::switchedOff()
{
    failure_ = 0;
    setReceiveOnly(0);
}

// One word, so that a reader never mixes two states of the radio.
void RadioMachine::publish()
{
    const int16_t code = failure_ ? failure_ : powerRefusal_;
    published_.store(static_cast<uint32_t>(static_cast<uint16_t>(code)) << 16 |
                     (powerRefusal_ ? 1u << 8 : 0) | (lost() ? 1u << 9 : 0) | static_cast<uint32_t>(state()),
                     std::memory_order_relaxed);
}

RadioStatus RadioMachine::status() const
{
    const uint32_t word = published_.load(std::memory_order_relaxed);
    return {static_cast<LinkState>(word & 0xFF), (word & 1u << 8) != 0, static_cast<int16_t>(word >> 16), (word & 1u << 9) != 0};
}

Refusals RadioMachine::takeRefusals(uint32_t nowMs)
{
    if (refusals_.count == 0 || !refusalLimit_.allow(nowMs))
        return {};
    return std::exchange(refusals_, {});
}

Failures RadioMachine::takeFailures(uint32_t nowMs)
{
    if (failures_.count == 0 || !failureLimit_.allow(nowMs))
        return {};
    return std::exchange(failures_, {});
}

} // namespace fw::radio
