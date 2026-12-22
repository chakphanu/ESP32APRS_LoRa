#include "RadioMachine.hpp"

namespace fw::radio {

Step RadioMachine::next(const LinkFacts &facts, uint32_t nowMs)
{
    if (state() == LinkState::Transmitting)
        return asyncTxProgress(facts.txDone, nowMs, machine_.snapshot().sinceMs) == TxProgress::Sending
                   ? Step::None : Step::FinishTx;
    if (!facts.enabled)
    {
        if (!rules_.dropWhenOff)
            return Step::None;
        gate_.reset();
        return Step::DropFrame;
    }
    if (!facts.present)
        return Step::Init;
    if (rules_.watchdog && !facts.txQueued && deadlinePassed(nowMs, listenUntil_))
        return Step::Init;
    if (facts.frameReady)
        return Step::Receive;
    if (!facts.txQueued)
        return Step::None;
    if (!facts.useCad)
        gate_.reset();
    else if (!rules_.scanEveryPass && gate_.deferred(nowMs))
        return Step::None;
    return Step::Transmit;
}

bool RadioMachine::arm(uint32_t nowMs, uint32_t windowMs)
{
    if (!dispatch(LinkEvent::Arm, nowMs))
        return false;
    listenUntil_ = nowMs + windowMs;
    return true;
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
    }
    return Decision::reject(LinkReason::Refused);
}

bool RadioMachine::dispatch(LinkEvent event, uint32_t nowMs)
{
    const auto outcome = machine_.dispatch(event, nowMs, rule);
    if (outcome != fw::fsm::Outcome::Rejected)
        return true;
    const uint16_t count = refusals_.count < UINT16_MAX ? refusals_.count + 1 : UINT16_MAX;
    refusals_ = {count, event, state()};
    return false;
}

Refusals RadioMachine::takeRefusals(uint32_t nowMs)
{
    if (refusals_.count == 0 || (reported_ && nowMs - reportedMs_ < refusalReportMs))
        return {};
    const Refusals taken = refusals_;
    refusals_ = {};
    reportedMs_ = nowMs;
    reported_ = true;
    return taken;
}

} // namespace fw::radio
