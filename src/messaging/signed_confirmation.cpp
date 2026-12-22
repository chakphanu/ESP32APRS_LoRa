#include "signed_confirmation.h"

#include <cstring>

namespace fw::signed_at {
namespace {
constexpr char label[] = "ESP32APRS confirm trial 3\n";

// All characters count, so the time tells nothing about where they differ.
bool sameHash(const char *a, const char *b)
{
    volatile uint8_t different = 0;
    for (size_t i = 0; i < trialHashChars; ++i)
        different = different | static_cast<uint8_t>(a[i] ^ b[i]);
    return !different;
}
} // namespace

bool readConfirmation(const char *text, uint32_t &index, const char *&secret)
{
    if (text[0] != '#' || !readIndex(text + 1, index) || text[4] != '!')
        return false;
    secret = text + 5;
    return strspn(secret, base32Digits) == secretChars && !secret[secretChars];
}

void hashSecret(const char *scope, const char *secret, char out[trialHashChars + 1])
{
    uint8_t hash[32];
    lms::sha256({{label, sizeof(label) - 1}, {scope, strlen(scope)}, {secret, secretChars}}, hash);
    // As one number of 192 bits, most significant digit first.
    for (size_t i = 0; i < trialHashChars; ++i)
    {
        const size_t low = 5 * (trialHashChars - 1 - i); // The lowest bit of this digit.
        const size_t at = lms::hashSize - 1 - low / 8;
        const unsigned pair = hash[at] | (at ? hash[at - 1] << 8 : 0);
        out[i] = base32Digits[pair >> low % 8 & 31];
    }
    out[trialHashChars] = 0;
}

void Confirmation::follow(const Trial *now)
{
    if (now && (!open || now->index != trial.index || strcmp(now->hash, trial.hash)))
    {
        trial = *now;
        given = pending = false;
    }
    open = now;
    pending = pending && open;
}

// Senders whom nobody has checked can cause these answers.
bool Confirmation::mayAnswer(uint32_t now)
{
    if (now - since >= 60 * 60000)
    {
        since = now;
        answers = 0;
    }
    return answers < answerLimit && ++answers;
}

Receiver::Taken Confirmation::receive(const char *from, const char *text, uint32_t now)
{
    uint32_t index;
    const char *secret;
    if (!readConfirmation(text, index, secret))
        return Receiver::Taken::Chat;
    if (open && index == trial.index)
    {
        char hash[trialHashChars + 1];
        hashSecret(trial.scope, secret, hash);
        if (sameHash(hash, trial.hash))
        {
            // The first one always counts. Repeats only get the answer again.
            pending = pending || !given || mayAnswer(now);
            given = true;
            return Receiver::Taken::Yes;
        }
    }
    if (wrong.kind == Event::Kind::None && readCall(from, wrong.sender) && mayAnswer(now))
    {
        wrong.kind = Event::Kind::NotConfirmed;
        wrong.index = index;
    }
    return Receiver::Taken::Dropped;
}

Event Confirmation::poll()
{
    Event event;
    if (pending)
    {
        pending = false;
        event.kind = Event::Kind::Confirmed;
        event.index = trial.index;
        return event;
    }
    event = wrong;
    wrong.kind = Event::Kind::None;
    return event;
}
} // namespace fw::signed_at
