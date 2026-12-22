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
    bool restart; // The batch ended with AT+RESET. Send the reply first.
};

// A batch with a command that is not allowed does not run at all. A command
// that fails ends the batch.
Outcome runCommands(uint32_t index, const char *commands, Executor &executor);

} // namespace fw::signed_at
