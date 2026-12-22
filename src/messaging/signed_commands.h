#pragma once

#include <cstddef>
#include <cstdint>

// Runs the commands of a batch whose signature is valid, and builds the one
// reply. What executes a command is supplied by the caller.
namespace fw::signed_at {
constexpr size_t replyChars = 67; // The longest APRS message text.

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
// that answers "ERR" ends the batch.
Outcome runCommands(uint32_t index, const char *commands, Executor &executor);

// False for commands that would tell a password to everybody who listens.
bool allowed(const char *command);
} // namespace fw::signed_at
