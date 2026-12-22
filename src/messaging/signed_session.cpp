#include "signed_session.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace fw::signed_at {
namespace {
constexpr char notSaved[] = "NOT STARTED, UNSAVED SETTINGS, SEND AT+RESET";
constexpr char notMarked[] = "NOT DONE, FLASH FAILED";
constexpr char noMemory[] = "NOT DONE, NO MEMORY";
constexpr char confirmedText[] = "CONFIRMED", refusedText[] = "NOT CONFIRMED";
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
        if (signal == Signal::NoMemory)
            return Decision::transition(Phase::Idle, Cause::SettingsFailed);
        if (signal == Signal::Changed)
            return Decision::transition(Phase::Applying, Cause::ReplySent);
        if (signal == Signal::Undone)
            return Decision::transition(Phase::Idle, Cause::SettingsFailed);
        break;
    case Phase::Applying:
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
    if (signal == Signal::Owner && phase != Phase::Idle)
        return Decision::transition(Phase::Idle, Cause::EndedByOwner);
    return Decision::reject(Cause::NotPossible);
}

// Tells the board about each plain command.
class Reporter final : public Executor
{
public:
    Reporter(Board &board, const char *sender) : board(board), sender(sender) {}
    void run(const char *command, char *reply, size_t size) override
    {
        board.run(command, reply, size);
        board.ranPlain(sender, command, reply);
    }
    bool accept(char *problem, size_t size) override { return board.accept(problem, size); }

private:
    Board &board;
    const char *const sender;
};

Outcome runAll(Board &board, const char *sender, uint32_t index, const char *commands, Source source)
{
    if (source == Source::Signed)
        return runCommands(index, commands, board, source);
    Reporter reporter(board, sender);
    const Outcome outcome = runCommands(index, commands, reporter, source);
    if (outcome.refused)
        board.ranPlain(sender, "all of them", "UNDONE");
    if (outcome.restart)
        board.ranPlain(sender, "AT+RESET", "RESTART"); // It runs later.
    return outcome;
}
} // namespace

void Session::send(Signal signal, uint32_t now)
{
    machine.dispatch(signal, now, decide);
}

void Session::begin(uint32_t now, bool restarted, uint32_t seed)
{
    if (restarted)
        limits.empty(now);
    plainTrials = seed;
}

// A plain answer has no number in front. It starts neither with "AT" nor with "#",
// so another device never takes it for a command.
void Session::answer(const char *to, Source source, uint32_t number, const char *text)
{
    if (source == Source::Plain)
        return board.reply(to, text, false);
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
        answer(event.sender, event.source, event.index, "NOT STORED");
        break;
    case Event::Kind::Expired:
        answer(event.sender, event.source, event.index, "EXPIRED");
        break;
    case Event::Kind::NoClock:
        answer(event.sender, event.source, event.index, "NO CLOCK, SIGN WITHOUT EXPIRY");
        break;
    case Event::Kind::Run:
        run(event, now);
        break;
    case Event::Kind::Confirmed:
        confirm(event, now);
        break;
    case Event::Kind::NotConfirmed:
        writeIndex(event.index, digits);
        snprintf(reply, sizeof(reply), "#%s %s", digits, refusedText);
        board.reply(event.sender, reply, false);
        break;
    }
}

void Session::confirm(const Event &event, uint32_t now)
{
    const bool right = event.source == trialSource && event.index == trial.index && canConfirm();
    char digits[4], reply[replyChars + 1];
    if (right && machine.state() == Phase::OnTrial)
    {
        send(Signal::Confirm, now);
        keep(now);
    }
    else if (event.source == Source::Plain)
    {
        // The one that is being saved gets its answer after that.
        if (!right || machine.state() == Phase::Idle)
            board.reply(event.sender, right ? confirmedText : refusedText, false);
    }
    else if (right && machine.state() == Phase::Idle)
    {
        // Repeated, perhaps because the answer got lost.
        writeIndex(event.index, digits);
        snprintf(reply, sizeof(reply), "#%s %s", digits, confirmedText);
        board.reply(sender, reply, false);
    }
}

void Session::run(const Event &event, uint32_t now)
{
    const Plan plan = planOf(event.text, event.source);
    const bool trialAsked = plan == Plan::Trial;
    const bool changes = plan == Plan::Run && changesSettings(event.text);
    // Strangers must not use up a signature of the owner. Questions disturb nothing.
    if (event.source == Source::Signed && (trialAsked || changes || (plan == Plan::Run && (savesSettings(event.text) || restartsDevice(event.text)))))
        endPlainTrial(now);
    // A stranger's restart would end a trial of the owner, and use up that signature.
    const bool endsSigned = event.source == Source::Plain && plan == Plan::Run && restartsDevice(event.text) && trialSource == Source::Signed;
    if ((trialAsked || endsSigned) && machine.state() != Phase::Idle)
        return answer(event.sender, event.source, event.index, "ANOTHER TRIAL IS RUNNING");
    if (event.source == Source::Plain && plan != Plan::Refused)
    {
        const uint32_t wait = limits.take(trialAsked || savesSettings(event.text), trialAsked || restartsDevice(event.text), now);
        if (wait)
        {
            char text[replyChars + 1];
            snprintf(text, sizeof(text), "NOT DONE, TRY AGAIN IN %u MIN", static_cast<unsigned>(wait / 60000 + 1));
            return answer(event.sender, event.source, event.index, text);
        }
    }
    if (trialAsked)
        return start(event, now);

    const bool restarts = plan == Plan::Run && restartsDevice(event.text);
    const auto refuse = [&](const char *reason) {
        if (event.source == Source::Plain)
            limits.giveBack(savesSettings(event.text), restarts);
        answer(event.sender, event.source, event.index, reason);
    };
    if (restarts && !board.holdUpdates())
        return refuse("NOT DONE, FIRMWARE UPDATE RUNS");
    if (restarts && event.source == Source::Plain && !board.markRestart())
    {
        board.releaseUpdates();
        return refuse(notMarked);
    }
    if (changes && !board.beginBatch())
    {
        if (restarts)
            cancelRestart(event.source);
        return refuse(noMemory);
    }
    const Outcome outcome = runAll(board, event.sender, event.index, event.text, event.source);
    if (changes && outcome.refused)
        board.undoBatch();
    if (changes)
        board.endBatch(false);
    if (restarts && !outcome.restart)
        cancelRestart(event.source); // A command before it failed, or a value was refused.
    if (outcome.refused && event.source == Source::Plain)
        limits.giveBack(savesSettings(event.text) && !outcome.wrote, restarts);
    board.reply(event.sender, outcome.reply, event.source == Source::Signed);
    if (outcome.restart)
    {
        send(Signal::Restart, now);
        queued = now;
        idle = false;
    }
}

// A plain trial keeps its mark.
void Session::cancelRestart(Source source)
{
    board.releaseUpdates();
    if (source == Source::Plain && !plainTrialOpen())
        board.unmarkRestart();
}

void Session::start(const Event &event, uint32_t now)
{
    // Flash must have the settings in use: they come back after the trial.
    // Saving them here would keep what somebody has only tried out so far.
    const char *problem = nullptr;
    if (!board.lockSettings())
        problem = notSaved;
    else
    {
        if (board.updateRuns())
            problem = "NOT STARTED, FIRMWARE UPDATE RUNS";
        else if (!board.restartAfter(changeLimit + hangLimit))
            problem = "NOT STARTED, NO MEMORY";
        else if (event.source == Source::Plain && !board.markRestart())
        {
            board.restartAfter(0);
            problem = notMarked;
        }
        if (problem)
            board.unlockSettings();
    }
    if (problem)
    {
        if (event.source == Source::Plain)
            limits.giveBack(true, true);
        return answer(event.sender, event.source, event.index, problem);
    }

    char text[replyChars + 1];
    trialSource = event.source;
    if (trialSource == Source::Plain)
    {
        trial = {};
        trial.index = ++plainTrials % 10;
        snprintf(text, sizeof(text), "TRIAL, CONFIRM WITH AT!%u WITHIN %u MIN", static_cast<unsigned>(trial.index),
                 static_cast<unsigned>(trialTime / 60000));
    }
    else
    {
        trial.index = event.index;
        strcpy(trial.scope, event.scope);
        memcpy(trial.hash, trialHash(event.text), trialHashChars);
        snprintf(text, sizeof(text), "TRIAL, CONFIRM WITHIN %u MIN", static_cast<unsigned>(trialTime / 60000));
    }
    trialOpen = true;
    strcpy(sender, event.sender);
    strcpy(commands, event.text);
    answerTrial(text);
    queued = now;
    idle = false;
    send(Signal::Trial, now);
}

void Session::keep(uint32_t now)
{
    tried = now;
    const bool first = machine.snapshot().retryCount == 0;
    if (board.keepSettings())
    {
        trialOpen = false;
        board.restartAfter(0);
        send(Signal::Saved, now);
        if (trialSource == Source::Plain)
        {
            limits.giveBack(false, true); // No restart follows.
            board.unmarkRestart();
        }
        return answerTrial(confirmedText);
    }
    send(Signal::NotSaved, now);
    if (first)
        answerTrial("NOT SAVED YET, TRYING AGAIN");
}

// The settings are the old ones, and no radio has seen others.
void Session::endUnchanged(Signal signal, uint32_t now)
{
    send(signal, now);
    trialOpen = false;
    board.restartAfter(0);
    board.unlockSettings();
    if (trialSource == Source::Plain)
    {
        limits.giveBack(true, true);
        board.unmarkRestart();
    }
}

void Session::giveUp(Signal signal, const char *reason, uint32_t now)
{
    endUnchanged(signal, now);
    answerTrial(reason);
}

void Session::change(uint32_t now)
{
    if (!board.radiosFree())
    {
        send(Signal::Busy, now);
        if (now - queued >= changeLimit)
            giveUp(Signal::GiveUp, "RADIO BUSY", now);
        return;
    }
    if (!board.settingsUntouched())
        return giveUp(Signal::Edited, notSaved, now);
    // The second one only takes the room for later.
    if (!board.beginBatch() || !board.captureSettings())
    {
        board.endBatch(false);
        return giveUp(Signal::NoMemory, noMemory, now);
    }
    const Outcome outcome = runAll(board, sender, trial.index, commands, trialSource);
    if (!outcome.complete)
        board.undoBatch(); // At once, so that the radio keeps the old settings.
    board.endBatch(outcome.complete && trialSource == Source::Plain);
    if (!outcome.complete)
    {
        endUnchanged(Signal::Undone, now);
        return board.reply(sender, outcome.reply, trialSource == Source::Signed);
    }
    board.captureSettings(); // What a confirmation saves.
    board.applyWifi();
    strcpy(result, outcome.reply);
    looked = now;
    waited = 0;
    board.restartAfter(setupLimit + hangLimit);
    send(Signal::Changed, now);
}

// Strangers get no answer and no tokens back: the owner has stopped them.
void Session::endPlainTrial(uint32_t now)
{
    if (!plainTrialOpen())
        return;
    const auto snapshot = machine.snapshot();
    trialOpen = false;
    board.undoTrial(snapshot.state == Phase::Saving || snapshot.reason == Cause::SaveFailed);
    board.restartAfter(0);
    board.unmarkRestart();
    send(Signal::Owner, now);
}

// The restart brings the old settings back.
void Session::fail(uint32_t now)
{
    board.restartAfter(replyLimit + hangLimit);
    send(Signal::Failed, now);
    queued = now;
    idle = false;
}

void Session::apply(uint32_t now)
{
    waited += std::min<uint32_t>(now - looked, 1000);
    looked = now;
    const Radios radios = board.radios();
    if (radios == Radios::Pending && waited < setupLimit)
        return;
    if (radios != Radios::Work)
    {
        fail(now);
        return answerTrial("RADIO REFUSED THE SETTINGS");
    }
    applied = now;
    board.restartAfter(trialTime + hangLimit);
    send(Signal::Applied, now);
    // With the new settings this shows that they work.
    if (trialSource == Source::Signed)
        return board.reply(sender, result, true);
    // Again with the number: the first answer may be lost, and this is the time to confirm.
    char text[replyChars + 1];
    static_assert(16 + 1 + 2 + 48 == replyChars);
    snprintf(text, sizeof(text), "CONFIRM WITH AT!%u: %.48s", static_cast<unsigned>(trial.index % 10), result);
    answerTrial(text);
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
    case Phase::Applying:
        apply(now);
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
    return {snapshot.state, snapshot.reason, trialSource, trial.index, running && passed < trialTime ? (trialTime - passed) / 1000 : 0};
}

bool Session::canConfirm() const
{
    const auto snapshot = machine.snapshot();
    return snapshot.state == Phase::OnTrial || snapshot.state == Phase::Saving ||
           (snapshot.state == Phase::Idle && snapshot.reason == Cause::Confirmed);
}

const Trial *Session::confirmable() const
{
    return trialSource == Source::Signed && canConfirm() ? &trial : nullptr;
}
} // namespace fw::signed_at
