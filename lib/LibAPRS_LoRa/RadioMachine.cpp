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
    if (!dispatch(LinkEvent::Arm, nowMs, gate_.waiting() ? LinkReason::ChannelBusy : LinkReason::Accepted))
        return false;
    listenUntil_ = nowMs + windowMs;
    return true;
}

RadioMachine::Decision RadioMachine::rule(LinkState state, LinkEvent event, LinkReason reason) const
{
    // A new setup ends any state, also a transmit whose end was never reported.
    if (state == LinkState::Transmitting && event != LinkEvent::TxEnd && event != LinkEvent::Close)
        return Decision::reject(LinkReason::OnAir);
    switch (event)
    {
    case LinkEvent::Close:
        return Decision::transition(LinkState::Off, reason);
    case LinkEvent::Arm:
        if (state == LinkState::Paused || state == LinkState::Off)
            return Decision::transition(gate_.waiting() ? LinkState::Waiting : LinkState::Listening, reason);
        break;
    case LinkEvent::Pause:
        if (state == LinkState::Listening || state == LinkState::Waiting)
            return Decision::transition(LinkState::Paused, reason);
        break;
    case LinkEvent::TxStart:
        if (state == LinkState::Paused)
            return Decision::transition(LinkState::Transmitting, reason);
        break;
    case LinkEvent::TxEnd:
        if (state == LinkState::Transmitting)
            return Decision::transition(LinkState::Paused, reason);
        break;
    }
    return Decision::reject(LinkReason::WrongState);
}

bool RadioMachine::dispatch(LinkEvent event, uint32_t nowMs, LinkReason reason)
{
    const auto outcome = machine_.dispatch(event, nowMs, [this, reason](LinkState state, LinkEvent input) {
        return rule(state, input, reason);
    });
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
