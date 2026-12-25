#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

// The log lines that wait for the network. Any task writes them, one task reads them.
// No lock, no clock and no I/O: the owner holds its lock around claim(), peek() and
// pop(), and gives the time. A text is written and read outside of the lock.
namespace fw::syslog {

class LineBuffer
{
public:
    static constexpr unsigned slots = 24;
    static constexpr size_t textSize = 224;
    static constexpr int32_t stuckMs = 5000; // The task of such a claim is gone.

    struct Line
    {
        std::atomic<uint32_t> state{0}; // The ticket of the claim, one more when the text is there.
        uint32_t atMs = 0;
        uint32_t lostBefore = 0;
        uint16_t length = 0;
        uint8_t severity = 0;
        char text[textSize] = {};
    };
    struct Claim
    {
        Line *line; // nullptr: the buffer is full
        uint32_t ticket;
    };
    struct Next
    {
        const Line *line; // nullptr: none is ready
        uint32_t lost;    // in front of it, told once
    };

    // The highest severity that is still wanted, 0 for none. No lock.
    void capture(uint8_t limit) { cut.store(highest - limit, std::memory_order_relaxed); }
    uint8_t limit() const { return highest - cut.load(std::memory_order_relaxed); }

    // Moves the indexes only. A full buffer keeps the old lines and counts the new one.
    Claim claim(uint32_t nowMs)
    {
        if (count == slots)
        {
            ++lost;
            return {nullptr, 0};
        }
        Line &line = lines[(first + count) % slots];
        ++count;
        ticket += 2;
        line.atMs = nowMs;
        line.lostBefore = lost;
        lost = 0;
        line.state.store(ticket, std::memory_order_relaxed);
        return {&line, ticket};
    }
    // After the text, the length and the severity are written. Without the lock.
    void publish(const Claim &claim)
    {
        uint32_t expected = claim.ticket; // Fails when the line was given up and claimed again.
        claim.line->state.compare_exchange_strong(expected, claim.ticket + 1, std::memory_order_release,
                                                  std::memory_order_relaxed);
    }

    // The oldest line stays until pop().
    Next peek(uint32_t nowMs)
    {
        while (count)
        {
            Line &line = lines[first];
            const bool ready = line.state.load(std::memory_order_acquire) & 1;
            if (!ready && static_cast<int32_t>(nowMs - line.atMs) >= stuckMs)
            {
                skipped += 1 + line.lostBefore;
                pop();
                continue;
            }
            const uint32_t missing = skipped + line.lostBefore;
            skipped = line.lostBefore = 0;
            return {ready ? &line : nullptr, missing};
        }
        const uint32_t missing = skipped + lost;
        skipped = lost = 0;
        return {nullptr, missing};
    }
    void pop()
    {
        if (!count)
            return;
        first = (first + 1) % slots;
        --count;
    }

private:
    static constexpr uint8_t highest = 7; // Debug.

    Line lines[slots];
    // How much of it is not wanted: 0 at the start, so all is captured until the settings are
    // known, and the buffer stays in the zeroed memory.
    std::atomic<uint8_t> cut{0};
    unsigned first = 0, count = 0;
    uint32_t ticket = 0, lost = 0, skipped = 0;
};

} // namespace fw::syslog
