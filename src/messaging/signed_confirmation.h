#pragma once

#include "signed_batch.h"
#include "signed_commands.h"

// Confirms a trial with one short message, "#00A!" and a secret. The signed
// batch that starts the trial has the hash of the secret, so its signature
// covers it. Whoever knows the secret made the batch.
//
// The secret is public once it is sent. It is worth nothing after that: every
// trial has a new one, and it can only keep what the owner has signed.
namespace fw::signed_at {
constexpr size_t secretChars = 32; // 160 random bits in base 32.
// "<ID of the key in hex>\n<device ID>\n<index>\n"
constexpr size_t scopeSize = 2 * lms::keyIdSize + 1 + deviceIdSize + 6;
static_assert(sizeof(Event::scope) == scopeSize);

struct Trial
{
    uint32_t index = 0;
    char scope[scopeSize] = {};
    char hash[trialHashChars + 1] = {};
};

// secret points into text. False if text is not a confirmation.
bool readConfirmation(const char *text, uint32_t &index, const char *&secret);

// SHA-256/192 of a label, the scope and the secret, in base 32.
void hashSecret(const char *scope, const char *secret, char out[trialHashChars + 1]);

// Checks confirmations as they come in. Anybody can send wrong ones with any
// callsign, so a wrong one changes nothing for the right one.
class Confirmation
{
public:
    // The trial that can be confirmed now, or was just confirmed. nullptr: none.
    void follow(const Trial *trial);
    // Chat: not a confirmation. Yes: the right one, also when it is repeated.
    // Dropped: a wrong one, or no trial runs. Do not acknowledge it.
    Receiver::Taken receive(const char *from, const char *text, uint32_t now);
    // Confirmed, NotConfirmed or None. For Session::handle().
    Event poll();

private:
    bool mayAnswer(uint32_t now);

    Trial trial;
    bool open = false, given = false, pending = false;
    Event wrong;
    uint32_t since = 0; // For the hourly limit of answers.
    unsigned answers = 0;
};
} // namespace fw::signed_at
