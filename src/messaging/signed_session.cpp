#include "signed_session.h"

#include <cstdio>
#include <cstring>

namespace fw::signed_at {
namespace {
using Decision = fsm::Decision<Phase, Cause>;

Decision decide(Phase phase, Signal signal)
{
    switch (phase)
    {
    case Phase::Idle:
        if (signal == Signal::Trial)
            return Decision::transition(Phase::Announced, Cause::Requested);
        if (signal == Signal::Restart)
            return Decision::transition(Phase::Restarting, Cause::Requested);
        break;
    case Phase::Announced:
        if (signal == Signal::Busy)
            return Decision::retry(Cause::RadioBusy);
        if (signal == Signal::GiveUp)
            return Decision::transition(Phase::Idle, Cause::RadioBusy);
        if (signal == Signal::Applied)
            return Decision::transition(Phase::OnTrial, Cause::ReplySent);
        if (signal == Signal::Failed)
            return Decision::transition(Phase::Restarting, Cause::SettingsFailed);
        break;
    case Phase::OnTrial:
        if (signal == Signal::Confirm)
            return Decision::transition(Phase::Saving, Cause::Requested);
        if (signal == Signal::Restart)
            return Decision::transition(Phase::Restarting, Cause::Requested);
        if (signal == Signal::Timeout)
            return Decision::transition(Phase::Restarting, Cause::NoConfirmation);
        break;
    case Phase::Saving:
        if (signal == Signal::Saved)
            return Decision::transition(Phase::Idle, Cause::Confirmed);
        if (signal == Signal::NotSaved)
            return Decision::transition(Phase::OnTrial, Cause::SaveFailed); // The time goes on.
        break;
    case Phase::Restarting:
        break;
    }
    return Decision::reject(Cause::NotPossible);
}
} // namespace

void Session::send(Signal signal, uint32_t now)
{
    machine.dispatch(signal, now, decide);
}

void Session::answer(const char *to, uint32_t number, const char *text)
{
    char digits[4], reply[replyChars + 1];
    writeIndex(number, digits);
    snprintf(reply, sizeof(reply), "#%s %s", digits, text);
    board.reply(to, reply, true);
}

bool Session::replyLeft(uint32_t now)
{
    if (!board.txIdle())
        idle = false;
    else if (!idle)
    {
        idle = true;
        idleSince = now;
    }
    return (idle && now - idleSince >= replySettle) || now - queued >= replyLimit;
}

void Session::handle(const Event &event, uint32_t now)
{
    char digits[4], reply[replyChars + 1];
    switch (event.kind)
    {
    case Event::Kind::None:
        break;
    case Event::Kind::Ask:
        writeIndex(event.index, digits);
        snprintf(reply, sizeof(reply), "#%s?%.*s", digits, static_cast<int>(commandParts + signatureParts), event.text);
        board.reply(event.sender, reply, false);
        break;
    case Event::Kind::WrongSignature:
        writeIndex(event.index, digits);
        snprintf(reply, sizeof(reply), "#%s WRONG SIGNATURE", digits);
        board.reply(event.sender, reply, false);
        break;
    case Event::Kind::NotStored:
        answer(event.sender, event.index, "NOT STORED");
        break;
    case Event::Kind::Expired:
        answer(event.sender, event.index, "EXPIRED");
        break;
    case Event::Kind::Run:
        run(event, now);
        break;
    }
}

void Session::run(const Event &event, uint32_t now)
{
    uint32_t confirms = 0;
    switch (planOf(event.text, confirms))
    {
    case Plan::Refused:
    case Plan::Run:
    {
        const Outcome outcome = runCommands(event.index, event.text, board);
        board.reply(event.sender, outcome.reply, true);
        if (outcome.restart)
        {
            send(Signal::Restart, now);
            queued = now;
            idle = false;
        }
        break;
    }
    case Plan::Trial:
        if (machine.state() != Phase::Idle)
            return answer(event.sender, event.index, "ANOTHER TRIAL IS RUNNING");
        // From here on flash has the old values, whatever happens next.
        if (!board.saveSettings())
            return answer(event.sender, event.index, "OLD SETTINGS NOT SAVED");
        board.holdSaves(true);
        index = event.index;
        strcpy(sender, event.sender);
        strcpy(commands, event.text);
        {
            char digits[4], text[replyChars + 1];
            writeIndex(index, digits);
            snprintf(text, sizeof(text), "TRIAL, NEEDS AT+CONFIRM=%s IN %u MIN", digits, static_cast<unsigned>(trialTime / 60000));
            answer(sender, index, text);
        }
        queued = now;
        idle = false;
        send(Signal::Trial, now);
        break;
    case Plan::Confirm:
        if (machine.state() != Phase::OnTrial || confirms != index)
            return answer(event.sender, event.index, "NO SUCH TRIAL");
        send(Signal::Confirm, now);
        board.holdSaves(false);
        if (board.saveSettings())
        {
            send(Signal::Saved, now);
            answer(event.sender, event.index, "CONFIRMED");
        }
        else
        {
            board.holdSaves(true);
            send(Signal::NotSaved, now);
            answer(event.sender, event.index, "NOT SAVED");
        }
        break;
    }
}

void Session::change(uint32_t now)
{
    if (!board.beginChange())
    {
        send(Signal::Busy, now);
        if (now - queued < changeLimit)
            return;
        send(Signal::GiveUp, now); // Nothing was changed yet.
        board.holdSaves(false);
        return answer(sender, index, "RADIO BUSY");
    }
    const Outcome outcome = runCommands(index, commands, board);
    const bool works = board.endChange(outcome.complete);
    // With the new settings this shows that they work.
    if (outcome.complete && !works)
        answer(sender, index, "RADIO REFUSED THE SETTINGS");
    else
        board.reply(sender, outcome.reply, true);
    if (outcome.complete && works)
    {
        applied = now;
        return send(Signal::Applied, now);
    }
    send(Signal::Failed, now);
    queued = now;
    idle = false;
}

void Session::poll(uint32_t now)
{
    switch (machine.state())
    {
    case Phase::Announced:
        if (replyLeft(now))
            change(now);
        break;
    case Phase::OnTrial:
        if (now - applied >= trialTime)
            send(Signal::Timeout, now);
        break;
    case Phase::Restarting:
        if (machine.snapshot().reason == Cause::NoConfirmation || replyLeft(now))
            board.restart();
        break;
    case Phase::Idle:
    case Phase::Saving:
        break;
    }
}

Session::Status Session::status(uint32_t now) const
{
    const auto snapshot = machine.snapshot();
    const uint32_t passed = now - applied;
    return {snapshot.state, snapshot.reason, index,
            snapshot.state == Phase::OnTrial && passed < trialTime ? (trialTime - passed) / 1000 : 0};
}
} // namespace fw::signed_at
