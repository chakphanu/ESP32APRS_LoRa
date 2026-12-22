#pragma once

#include "signed_batch.h"
#include "signed_commands.h"
#include "signed_confirmation.h"

// Sends a signed batch that somebody pasted, message by message, and repeats
// only what the other device misses. It knows no key: it checks that the text
// is complete, and the other device checks the signature. Has no I/O and no
// clock of its own. One owner calls it at a time.
namespace fw::signed_at {
constexpr size_t pasteLimit = 4096;          // Characters. A batch with whole packets needs about 2300.
constexpr uint32_t minPace = 2000, defaultPace = 10000, maxPace = 25000; // Less than askAfter.
constexpr uint32_t answerWait = 100000;      // Longer than two requests of the other device take.
constexpr unsigned roundLimit = 3;           // Times that all parts go out without any answer.
constexpr unsigned sendFactor = 4;           // At most this many messages per part.
constexpr uint32_t confirmGap = 30000;      // Between repeats of a confirmation.
constexpr unsigned confirmLimit = 10;        // Times that it goes out.
constexpr uint32_t sendLimit = 45 * 60000;   // Less than lifeLimit.

enum class PasteError : uint8_t
{
    None,
    Busy,            // Still sending.
    NoMemory,
    TooLong,
    NoParts,         // Nothing but empty lines. confirm(): no batch was sent since the start.
    NotAPart,        // This line is no message of a batch. confirm(): not a confirmation.
    TwoBatches,      // This line has another index, sender or target than the first. confirm(): another index.
    TwoVersions,     // This line differs from an earlier one for the same part.
    MissingPart,
    WrongChecksum,   // The parts do not belong together, or a character changed.
    WrongSender,     // Signed for another callsign than the one of this device.
    WrongTarget,     // No callsign, the one of this device, or not the one in the packets.
    TooEarly,        // confirm(): no answer yet that came after the change of the settings.
};

class BatchSender
{
public:
    // The output of "signed_at.py sign", with or without --tnc2. mycall is the
    // message callsign of this device. target may be empty if the lines are
    // packets, which name it. line gets the number of the wrong line, or 0.
    // With an error the last batch stays. Not possible while sending.
    PasteError load(const char *text, size_t size, const char *target, const char *mycall, unsigned &line);
    // False without a loaded batch, or while sending.
    bool start(uint32_t pace, uint32_t now);
    // Send the line of "signed_at.py confirm" for the batch that was sent last,
    // until the device answers CONFIRMED. Refused as long as the device has
    // only announced the trial: a repeat would confirm it right after the
    // change. Anybody can fake the later answer, so only the owner can tell that
    // the device still works with the new settings. Never call it without them.
    PasteError confirm(const char *text, size_t size, uint32_t now);
    void cancel(uint32_t now);

    // The next message for target(), to send once and without a number. False
    // if it is not time yet. txIdle: nothing waits in the transmit queue.
    bool poll(uint32_t now, bool txIdle, char out[replyChars + 1]);
    // Offer a message to this device, without its number. True if it is an
    // answer to the batch. It may still be shown as chat.
    bool receive(const char *from, const char *text, uint32_t now);

    enum class State : uint8_t { Empty, Loaded, Sending, Waiting, Answered, Refused, NoAnswer, Cancelled, Confirming };
    struct Progress
    {
        State state;
        uint32_t index;
        uint8_t parts;    // Of the batch.
        uint8_t left;     // To send before the next wait.
        uint8_t requests; // Of the other device for missing parts.
        uint16_t sent;    // Messages, with repeats.
        uint32_t seconds; // Since start(), until the answer.
        const char *answer; // The last one, or "". Valid until the next call.
        bool mayConfirm;    // A trial whose settings may be in use. confirm() would start.
    };
    Progress progress(uint32_t now) const;
    const char *target() const { return to; }

private:
    bool busy() const { return state == State::Sending || state == State::Waiting || state == State::Confirming; }
    // load() into a new object.
    PasteError read(const char *text, size_t size, const char *target, const char *mycall, unsigned &line);
    void finish(State result, uint32_t now);

    State state = State::Empty;
    uint32_t index = 0;
    char to[callSize] = {};
    uint32_t have = 0, pending = 0; // Masks of part numbers.
    uint8_t lastCommand = 0;        // Its number.
    uint8_t requests = 0, rounds = 0;
    uint16_t sent = 0;
    uint32_t gap = defaultPace, started = 0, lastSent = 0, ended = 0;
    uint8_t confirms = 0;
    bool trial = false;   // The batch starts one.
    bool changed = false; // An answer came that is not the announcement of a trial.
    char answer[replyChars + 1] = {};
    char secret[secretChars + 1] = {};
    char own[callSize] = {};
    Part parts[commandParts + signatureParts] = {};
};
} // namespace fw::signed_at
