#pragma once

#include "core/fsm.h"
#include "signed_batch.h"
#include "signed_commands.h"

// What a device does with the events of a Receiver: it answers, runs commands,
// restarts after the answer has left, and puts settings on trial that can cut
// the connection. Has no I/O and no clock of its own. One task calls it.
//
// A trial never writes its values to flash. The old values are saved before
// it, and saving stays blocked until a signed AT+CONFIRM=<index of the trial>
// arrives. Without one the device restarts after 10 minutes. A restart for any
// other reason, such as a power cut, brings the old values back as well.
namespace fw::signed_at {
constexpr uint32_t trialTime = 10 * 60000; // From the change until the confirmation.
constexpr uint32_t replySettle = 2000;     // The queue stays empty this long.
constexpr uint32_t replyLimit = 60000;     // Then go on, although an answer may be lost.
constexpr uint32_t changeLimit = 120000;   // For the radio to become free, with the time above.

class Board : public Executor
{
public:
    // Queue a message. repeat: until it is acknowledged. Otherwise once,
    // because nobody has checked who asked for it.
    virtual void reply(const char *to, const char *text, bool repeat) = 0;
    virtual bool txIdle() = 0;
    // Write the present settings to flash. False if not certain.
    virtual bool saveSettings() = 0;
    // While held, no other part of the firmware may write settings to flash.
    // A restart must still be possible.
    virtual void holdSaves(bool hold) = 0;
    // Take the radio, so that it never works with half of the new settings.
    // False if it is busy. endChange() follows every success. It gives the
    // radio back, after a setup with the new settings if apply is true.
    virtual bool beginChange() = 0;
    virtual bool endChange(bool apply) = 0;
    virtual void restart() = 0;

protected:
    ~Board() = default;
};

enum class Phase : uint8_t { Idle, Announced, OnTrial, Saving, Restarting };
enum class Signal : uint8_t { Init, Restart, Trial, Busy, GiveUp, Applied, Failed, Confirm, Saved, NotSaved, Timeout };
enum class Cause : uint8_t { Initial, Requested, ReplySent, RadioBusy, SettingsFailed, Confirmed, SaveFailed, NoConfirmation, NotPossible };

class Session
{
public:
    explicit Session(Board &board) : board(board) {}

    // Poll the receiver only when this is true. Parts can always come in.
    bool ready() const { return machine.state() == Phase::Idle || machine.state() == Phase::OnTrial; }
    void handle(const Event &event, uint32_t now);
    // Call at least once per second, also while the feature is switched off.
    void poll(uint32_t now);

    struct Status
    {
        Phase phase;
        Cause cause;
        uint32_t index;       // Of the trial.
        uint32_t secondsLeft; // Until the old values return. Only on trial.
    };
    Status status(uint32_t now) const;

private:
    void run(const Event &event, uint32_t now);
    void answer(const char *to, uint32_t index, const char *text);
    void change(uint32_t now);
    void send(Signal signal, uint32_t now);
    bool replyLeft(uint32_t now);

    Board &board;
    fsm::Machine<Phase, Signal, Cause> machine{Phase::Idle, Signal::Init, Cause::Initial, 0};
    // The batch on trial.
    uint32_t index = 0, applied = 0;
    char sender[callSize] = {};
    char commands[commandChars + 1] = {};
    // The wait for an answer to leave.
    uint32_t queued = 0, idleSince = 0;
    bool idle = false;
};
} // namespace fw::signed_at
