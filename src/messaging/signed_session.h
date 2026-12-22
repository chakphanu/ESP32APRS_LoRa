#pragma once

#include "core/fsm.h"
#include "plain_commands.h"
#include "signed_batch.h"
#include "signed_commands.h"
#include "signed_confirmation.h"

// What a device does with the events of a Receiver: it answers, runs commands,
// restarts after the answer has left, and puts settings on trial that can cut
// the connection. Has no I/O and no clock of its own. One task calls it.
//
// A trial never writes its values to flash, and neither what was only in RAM
// before it: it starts only if flash already has the settings in use. Saving
// stays blocked until the confirmation arrives. That saves what the batch has
// changed, but not what somebody else has edited meanwhile. Without one the device
// restarts after 10 minutes. A restart for any other reason, such as a power
// cut, brings the old values back as well. If the new settings make the task
// hang, a timer of the board restarts the device a little later.
//
// Plain commands, whose sender nobody has checked, go the same way. What they may
// write and restart is limited, and each answer goes out once. They confirm a trial
// with its number instead of a secret. A signed trial still needs its secret.
namespace fw::signed_at {
constexpr uint32_t trialTime = 10 * 60000; // From the change until the confirmation.
constexpr uint32_t replySettle = 2000;     // The queue stays empty this long.
constexpr uint32_t replyLimit = 60000;     // Then go on, although an answer may be lost.
constexpr uint32_t saveGap = 30000;        // Before another try to save confirmed settings.
constexpr uint32_t changeLimit = 120000;   // For the radio to become free, with the time above.
constexpr uint32_t setupLimit = 60000;     // For the radios to work with the new settings.
constexpr uint32_t hangLimit = 60000;      // Later than planned. Then the task that calls a Session hangs.

// Of all radios. Pending: at least one chip does not have the settings in use yet.
enum class Radios : uint8_t { Pending, Work, Refused };

class Board : public Executor
{
public:
    // Queue a message. repeat: until it is acknowledged. Otherwise once,
    // because nobody has checked who asked for it.
    virtual void reply(const char *to, const char *text, bool repeat) = 0;
    virtual bool txIdle() = 0;
    // From now on nobody may write settings to flash. False, and no change, if
    // flash does not have exactly the settings in use, or a save is on its way.
    // A restart must still be possible.
    virtual bool lockSettings() = 0;
    virtual void unlockSettings() = 0;
    // A firmware update, which a restart would break. None starts while locked.
    virtual bool updateRuns() = 0;
    // Before a restart that waits for its answer to leave: no update may start from
    // now on. False if one runs. During a trial none can run.
    virtual bool holdUpdates() = 0;
    virtual void releaseUpdates() = 0;
    // Around the commands of a batch that changes settings. Begin copies them for
    // accept() and undo. False without memory.
    virtual bool beginBatch() = 0;
    virtual void undoBatch() = 0;
    // onTrial: keep the copy for undoTrial(), until unlockSettings().
    virtual void endBatch(bool onTrial) = 0;
    // Bring the settings from before the trial back, if it has changed them, and unlock.
    // The radios follow by themselves, and a plain trial cannot change Wi-Fi.
    // inFlash: a save of the trial was tried, so flash needs them too.
    virtual void undoTrial(bool inFlash) = 0;
    // Untouched: nobody has edited the settings since lockSettings(). Capture: copy
    // them, into the room of an earlier copy if there is one, so only the first can fail.
    virtual bool settingsUntouched() = 0;
    virtual bool captureSettings() = 0;
    // Write the copy to flash and unlock. False if not certain: they stay locked.
    virtual bool keepSettings() = 0;
    // No radio has a frame, which would keep the new settings from its chip.
    virtual bool radiosFree() = 0;
    // The radios follow the settings by themselves. This tells how that went.
    virtual Radios radios() = 0;
    virtual void applyWifi() = 0;
    virtual void restart() = 0;
    // Remember over a restart that a plain command has caused it, whatever ends the
    // device before that. False, and no restart may follow, if that is not possible.
    virtual bool markRestart() = 0;
    virtual void unmarkRestart() = 0;
    // Restart after this time, even if the calling task hangs by then. This
    // replaces an earlier time, and 0 ends it. False if that is not possible.
    virtual bool restartAfter(uint32_t ms) = 0;
    // A plain command has run. command and answer are text from the air.
    virtual void ranPlain(const char *sender, const char *command, const char *answer) = 0;

protected:
    ~Board() = default;
};

enum class Phase : uint8_t { Idle, Announced, Applying, OnTrial, Saving, Restarting };
enum class Signal : uint8_t { Init, Restart, Trial, Busy, GiveUp, Edited, NoMemory, Undone, Changed, Applied, Failed, Confirm, Saved, NotSaved, Timeout, Owner };
enum class Cause : uint8_t { Initial, Requested, ReplySent, RadioBusy, SettingsEdited, SettingsFailed, Confirmed, SaveFailed, NoConfirmation, EndedByOwner, NotPossible };

class Session
{
public:
    explicit Session(Board &board) : board(board) {}

    // Poll the receiver only when this is true. Parts can always come in, and
    // a Confirmation is always polled.
    bool ready() const { return machine.state() == Phase::Idle || machine.state() == Phase::OnTrial; }
    // The same for signed batches. A plain trial does not keep them waiting.
    bool readyForSigned() const { return ready() || plainTrialOpen(); }
    void handle(const Event &event, uint32_t now);
    // Call before the first event. restarted: a plain command has, or may have, caused
    // the last restart, so the next one has to wait. The first plain trial has the
    // number after seed.
    void begin(uint32_t now, bool restarted, uint32_t seed);
    // Call at least once per second, also while the feature is switched off.
    void poll(uint32_t now);
    // The owner wants to save or to update, or sends a signed batch that changes something:
    // a plain trial ends at once, with the old settings. A restart that a command has ordered still comes. A signed trial is the
    // owner's own and goes on. Not from another task during the calls above.
    void endPlainTrial(uint32_t now);

    struct Status
    {
        Phase phase;
        Cause cause;
        Source source;        // Of the trial.
        uint32_t index;       // Of the trial. The number of a plain one has one decimal digit.
        uint32_t secondsLeft; // Until the old values return. Only on trial.
    };
    Status status(uint32_t now) const;

    // For Confirmation::follow() after every poll(). nullptr for a plain trial, which
    // comes to handle() as an event. A trial can be confirmed
    // only while its settings are in use, so not before the owner has seen them
    // work. After that a repeated confirmation still gets its answer.
    const Trial *confirmable() const;

private:
    void run(const Event &event, uint32_t now);
    void start(const Event &event, uint32_t now);
    void confirm(const Event &event, uint32_t now);
    bool canConfirm() const;
    bool plainTrialOpen() const { return trialOpen && trialSource == Source::Plain; }
    void answer(const char *to, Source source, uint32_t index, const char *text);
    void answerTrial(const char *text) { answer(sender, trialSource, trial.index, text); }
    void change(uint32_t now);
    void apply(uint32_t now);
    void fail(uint32_t now);
    void cancelRestart(Source source);
    void endUnchanged(Signal signal, uint32_t now);
    void giveUp(Signal signal, const char *reason, uint32_t now);
    void keep(uint32_t now);
    void send(Signal signal, uint32_t now);
    bool replyLeft(uint32_t now);

    Board &board;
    fsm::Machine<Phase, Signal, Cause> machine{Phase::Idle, Signal::Init, Cause::Initial, 0};
    PlainLimits limits;
    uint32_t plainTrials = 0;
    // The batch on trial.
    Trial trial;
    Source trialSource = Source::Signed;
    bool trialOpen = false; // It keeps the settings locked.
    uint32_t applied = 0, tried = 0; // When the radios worked, and the last try to save.
    uint32_t looked = 0, waited = 0; // For the radios. The time asleep does not count.
    char result[replyChars + 1] = {}; // Of the commands, until the radios work.
    char sender[callSize] = {};
    char commands[commandChars + 1] = {};
    // The wait for an answer to leave.
    uint32_t queued = 0, idleSince = 0;
    bool idle = false;
};
} // namespace fw::signed_at
