#pragma once

#include "signed_batch.h"

// Runs the commands of a batch whose signature is valid, or of a message in the
// mode Insecure, and builds the one reply. Both may change the same settings.
// What executes a command is supplied by the caller.
namespace fw::signed_at {
constexpr size_t replyChars = 67; // The longest APRS message text.

// Refused: not in the list of allowed commands. Trial: can cut the connection
// to the device, so it must not become permanent without a confirmation.
enum class Rule : uint8_t { Refused, Run, Trial };
// Nobody has checked who sends a plain command. It may only read what it can also
// change, and the time.
Rule ruleOf(const char *command, Source source = Source::Signed);

// A batch for a trial starts with "AT+TRIAL=<hash>^". The hash belongs to the
// secret that confirms the trial, see signed_confirmation.h.
constexpr size_t trialHashChars = 39; // 192 bits in base 32.
// Points to the hash, or nullptr if the batch does not start this way.
const char *trialHash(const char *commands);

// What a whole batch is. Refused: it has a command that is not allowed,
// something after a restart, anything but a restart after a save, a command that would save or end
// a trial together with one that needs it, or not exactly the start that belongs to
// its commands.
// Plain commands never have that start.
enum class Plan : uint8_t { Refused, Run, Trial };
Plan planOf(const char *commands, Source source = Source::Signed);
// What commands that are not refused do besides a trial.
bool savesSettings(const char *commands);
bool restartsDevice(const char *commands);
bool changesSettings(const char *commands);

class Executor
{
public:
    // Write the reply to one command. It must hide passwords and keys, as
    // handleATCommand() does for AtSource::Message.
    virtual void run(const char *command, char *reply, size_t size) = 0;
    // All settings of the batch have their new values, and nothing has saved them yet.
    // False, with the reason, if one of them may not have it. Then all have the old ones.
    virtual bool accept(char *problem, size_t size) = 0;

protected:
    ~Executor() = default;
};

struct Outcome
{
    // "#00A 2/2 OK^1": commands that ran of all, then their replies. The start
    // of a trial does not count as a command. Without the index if they are plain.
    // "#00A NOT DONE, digi_beacon interval out_of_range": refused. A command that has
    // failed is named: "#00A NOT DONE, ERR: AT+DIGI_EN=9".
    char reply[replyChars + 1];
    bool restart;  // The batch ended with AT+RESET. Send the reply first.
    bool complete; // No command failed or was refused.
    bool refused;  // A value or the save failed. Undo the settings that did change.
    bool wrote;    // A save was tried, also if it failed.
};

// Runs a batch for Plan::Run or Plan::Trial. Nothing of another one runs. A
// command that fails ends the batch.
Outcome runCommands(uint32_t index, const char *commands, Executor &executor, Source source = Source::Signed);

} // namespace fw::signed_at
