#pragma once

#include "signed_commands.h"
#include <string_view>

// Commands of messages without a signature, for CommandMode::Insecure. Nobody
// knows who sent them, so what they can cost is limited: messages, answers,
// writes to flash and restarts. Has no I/O and no clock of its own.
// See docs/firmware/signed-at.md.
namespace fw::signed_at {
constexpr unsigned plainBurst = 6;                // Messages at once,
constexpr uint32_t plainGap = 2 * 60000;          // and then one after every gap. Each has one answer.
constexpr unsigned writeBurst = 3;                // The same for writes to flash,
constexpr uint32_t writeGap = 20 * 60000;
constexpr uint32_t restartGap = 60 * 60000;       // and for restarts, one at once.
constexpr uint32_t numberedRepeat = 10 * 60000;   // The same message with the same number is a repeat.
constexpr uint32_t unnumberedRepeat = 2 * 60000;  // Without a number, a person may mean it again.

// "burst" things at once, and one more after every gap.
class Allowance
{
public:
    constexpr Allowance(unsigned burst, uint32_t gap) : burst(burst), gap(gap), left(burst) {}
    // From now on as if everything was used just now.
    void empty(uint32_t now);
    // The time until the next one, 0 if there is one now.
    uint32_t wait(uint32_t now);
    // Only after wait() was 0.
    void take() { --left; }
    void giveBack() { left += left < burst; }

private:
    unsigned burst;
    uint32_t gap;
    unsigned left;
    uint32_t since = 0; // The next one comes a gap after this.
};

// What commands without a signature may still do to flash and to the uptime.
class PlainLimits
{
public:
    // After a restart. Without this, each one would allow the next.
    void empty(uint32_t now);
    // Takes what is needed, or nothing. Returns the time until all of it is there, 0 if it was taken.
    uint32_t take(bool write, bool restart, uint32_t now);
    void giveBack(bool write, bool restart);

private:
    Allowance writes{writeBurst, writeGap}, restarts{1, restartGap};
};

// "AT!7" keeps the settings of trial 7.
bool readPlainConfirmation(std::string_view text, uint32_t &trial);

// Takes each message once, although it comes again from a digipeater, from
// APRS-IS or from a sender that has not heard the ACK.
class PlainReceiver
{
public:
    // number is that of the message, or empty. Chat: not a command. Dropped: over
    // the limit, or the last one still waits. Do not acknowledge it, so that its
    // sender tries again.
    Receiver::Taken receive(const char *from, std::string_view text, std::string_view number, uint32_t now);
    // Run, Confirmed or None. Commands wait until ready is true. A confirmation does
    // not: before the new settings are in use it must fail, not wait for them.
    Event poll(bool ready);

private:
    static constexpr size_t kept = plainBurst + numberedRepeat / plainGap; // More are not taken in that time.
    struct Heard
    {
        uint64_t hash;
        uint32_t at, lasts; // lasts is 0 for an empty place.
    } heard[kept] = {};
    size_t oldest = 0;
    Allowance messages{plainBurst, plainGap};
    bool waiting = false, confirms = false;
    uint32_t trial = 0;
    char sender[callSize] = {};
    char commands[replyChars + 1] = {};
};
} // namespace fw::signed_at
