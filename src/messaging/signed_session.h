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
constexpr uint32_t hangLimit = 60000;      // Later than planned. Then the task that calls a Session hangs.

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
    // Between beginChange() and endChange(). Untouched: nobody has edited the
    // settings since lockSettings(). Capture: copy them for keepSettings().
    virtual bool settingsUntouched() = 0;
    virtual bool captureSettings() = 0;
    // Write the copy to flash and unlock. False if not certain: they stay locked.
    virtual bool keepSettings() = 0;
    // Take the radio, so that it never works with half of the new settings.
    // False if it is busy. endChange() follows every success. It gives the
    // radio back, after a setup with the new settings if apply is true.
    virtual bool beginChange() = 0;
    virtual bool endChange(bool apply) = 0;
    virtual void restart() = 0;
    // Restart after this time, even if the calling task hangs by then. This
    // replaces an earlier time, and 0 ends it. False if that is not possible.
    virtual bool restartAfter(uint32_t ms) = 0;
    // A plain command has run. command and answer are text from the air.
    virtual void ranPlain(const char *sender, const char *command, const char *answer) = 0;

protected:
    ~Board() = default;
};

enum class Phase : uint8_t { Idle, Announced, OnTrial, Saving, Restarting };
enum class Signal : uint8_t { Init, Restart, Trial, Busy, GiveUp, Edited, Applied, Failed, Confirm, Saved, NotSaved, Timeout };
enum class Cause : uint8_t { Initial, Requested, ReplySent, RadioBusy, SettingsEdited, SettingsFailed, Confirmed, SaveFailed, NoConfirmation, NotPossible };

class Session
{
public:
    explicit Session(Board &board) : board(board) {}

    // Poll the receiver only when this is true. Parts can always come in, and
    // a Confirmation is always polled.
    bool ready() const { return machine.state() == Phase::Idle || machine.state() == Phase::OnTrial; }
    void handle(const Event &event, uint32_t now);
    // Call before the first event. restarted: the device was not switched on just
    // now, so plain commands may have restarted it. The first plain trial has the
    // number after seed.
    void begin(uint32_t now, bool restarted, uint32_t seed);
    // Call at least once per second, also while the feature is switched off.
    void poll(uint32_t now);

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
    void answer(const char *to, Source source, uint32_t index, const char *text);
    void answerTrial(const char *text) { answer(sender, trialSource, trial.index, text); }
    void change(uint32_t now);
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
    uint32_t applied = 0, tried = 0; // The change, and the last try to save it.
    char sender[callSize] = {};
    char commands[commandChars + 1] = {};
    // The wait for an answer to leave.
    uint32_t queued = 0, idleSince = 0;
    bool idle = false;
};
} // namespace fw::signed_at
