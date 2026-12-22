#include "signed_session.h"

#include <cstdio>
#include <cstring>

namespace fw::signed_at {
namespace {
constexpr char notSaved[] = "NOT STARTED, SAVE THE SETTINGS IN USE FIRST";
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
        if (signal == Signal::Edited)
            return Decision::transition(Phase::Idle, Cause::SettingsEdited);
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
            return Decision::retry(Cause::SaveFailed);
        if (signal == Signal::Timeout)
            return Decision::transition(Phase::Restarting, Cause::SaveFailed);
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
    case Event::Kind::NoClock:
        answer(event.sender, event.index, "NO CLOCK, SIGN WITHOUT EXPIRY");
        break;
    case Event::Kind::Run:
        run(event, now);
        break;
    case Event::Kind::Confirmed:
        if (event.index != trial.index)
            break;
        if (machine.state() == Phase::OnTrial)
        {
            send(Signal::Confirm, now);
            keep(now);
        }
        else if (confirmable() && machine.state() == Phase::Idle)
        {
            // Repeated, perhaps because the answer got lost.
            writeIndex(event.index, digits);
            snprintf(reply, sizeof(reply), "#%s CONFIRMED", digits);
            board.reply(sender, reply, false);
        }
        break;
    case Event::Kind::NotConfirmed:
        writeIndex(event.index, digits);
        snprintf(reply, sizeof(reply), "#%s NOT CONFIRMED", digits);
        board.reply(event.sender, reply, false);
        break;
    }
}

void Session::run(const Event &event, uint32_t now)
{
    switch (planOf(event.text))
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
        // Flash must have the settings in use: they come back after the trial.
        // Saving them here would keep what somebody has only tried out so far.
        if (!board.lockSettings())
            return answer(event.sender, event.index, notSaved);
        if (board.updateRuns())
        {
            board.unlockSettings();
            return answer(event.sender, event.index, "NOT STARTED, FIRMWARE UPDATE RUNS");
        }
        if (!board.restartAfter(changeLimit + hangLimit))
        {
            board.unlockSettings();
            return answer(event.sender, event.index, "NOT STARTED, NO MEMORY");
        }
        trial.index = event.index;
        strcpy(trial.scope, event.scope);
        memcpy(trial.hash, trialHash(event.text), trialHashChars);
        strcpy(sender, event.sender);
        strcpy(commands, event.text);
        {
            char text[replyChars + 1];
            snprintf(text, sizeof(text), "TRIAL, CONFIRM WITHIN %u MIN", static_cast<unsigned>(trialTime / 60000));
            answer(sender, trial.index, text);
        }
        queued = now;
        idle = false;
        send(Signal::Trial, now);
        break;
    }
}

void Session::keep(uint32_t now)
{
    tried = now;
    const bool first = machine.snapshot().retryCount == 0;
    if (board.keepSettings())
    {
        board.restartAfter(0);
        send(Signal::Saved, now);
        return answer(sender, trial.index, "CONFIRMED");
    }
    send(Signal::NotSaved, now);
    if (first)
        answer(sender, trial.index, "NOT SAVED YET, TRYING AGAIN");
}

// Nothing was changed yet.
void Session::giveUp(Signal signal, const char *reason, uint32_t now)
{
    send(signal, now);
    board.restartAfter(0);
    board.unlockSettings();
    answer(sender, trial.index, reason);
}

void Session::change(uint32_t now)
{
    if (!board.beginChange())
    {
        send(Signal::Busy, now);
        if (now - queued >= changeLimit)
            giveUp(Signal::GiveUp, "RADIO BUSY", now);
        return;
    }
    if (!board.settingsUntouched())
    {
        board.endChange(false);
        return giveUp(Signal::Edited, notSaved, now);
    }
    const Outcome outcome = runCommands(trial.index, commands, board);
    const bool captured = outcome.complete && board.captureSettings();
    const bool works = board.endChange(captured);
    // With the new settings this shows that they work.
    if (outcome.complete && !captured)
        answer(sender, trial.index, "NO MEMORY");
    else if (outcome.complete && !works)
        answer(sender, trial.index, "RADIO REFUSED THE SETTINGS");
    else
        board.reply(sender, outcome.reply, true);
    if (captured && works)
    {
        applied = now;
        board.restartAfter(trialTime + hangLimit);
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
    case Phase::Saving:
        if (now - applied >= trialTime)
            send(Signal::Timeout, now);
        else if (now - tried >= saveGap)
            keep(now);
        break;
    case Phase::Restarting:
        if (machine.snapshot().reason == Cause::NoConfirmation || machine.snapshot().reason == Cause::SaveFailed || replyLeft(now))
            board.restart();
        break;
    case Phase::Idle:
        break;
    }
}

Session::Status Session::status(uint32_t now) const
{
    const auto snapshot = machine.snapshot();
    const uint32_t passed = now - applied;
    const bool running = snapshot.state == Phase::OnTrial || snapshot.state == Phase::Saving;
    return {snapshot.state, snapshot.reason, trial.index, running && passed < trialTime ? (trialTime - passed) / 1000 : 0};
}

const Trial *Session::confirmable() const
{
    const auto snapshot = machine.snapshot();
    const bool can = snapshot.state == Phase::OnTrial || snapshot.state == Phase::Saving ||
                     (snapshot.state == Phase::Idle && snapshot.reason == Cause::Confirmed);
    return can ? &trial : nullptr;
}
} // namespace fw::signed_at
