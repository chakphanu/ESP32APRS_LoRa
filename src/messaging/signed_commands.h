#pragma once

#include <cstddef>
#include <cstdint>

// Runs the commands of a batch whose signature is valid, and builds the one
// reply. What executes a command is supplied by the caller.
namespace fw::signed_at {
constexpr size_t replyChars = 67; // The longest APRS message text.

// Refused: not in the list of allowed commands. Trial: can cut the connection
// to the device, so it must not become permanent without a confirmation.
enum class Rule : uint8_t { Refused, Run, Trial };
Rule ruleOf(const char *command);

// What a whole batch is. Refused: it has a command that is not allowed,
// something after a restart, or a command that would save or end a trial
// together with one that needs it. Confirm: it is only AT+CONFIRM=<index of
// the batch on trial>, and confirms gets that index.
enum class Plan : uint8_t { Refused, Run, Trial, Confirm };
Plan planOf(const char *commands, uint32_t &confirms);

class Executor
{
public:
    // Write the reply to one command. It must hide passwords and keys, as
    // handleATCommand() does for AtSource::Message.
    virtual void run(const char *command, char *reply, size_t size) = 0;

protected:
    ~Executor() = default;
};

struct Outcome
{
    // "#00A 2/2 OK^1": commands that ran of all, then their replies.
    char reply[replyChars + 1];
    bool restart;  // The batch ended with AT+RESET. Send the reply first.
    bool complete; // No command failed or was refused.
};

// Runs a batch for Plan::Run or Plan::Trial. Nothing of another one runs. A
// command that fails ends the batch.
Outcome runCommands(uint32_t index, const char *commands, Executor &executor);

} // namespace fw::signed_at
