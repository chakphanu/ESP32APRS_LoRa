#pragma once

#include "app/log_lines.h"

#include <algorithm>
#include <cstring>

// The history of the log lines. No lock, no clock and no I/O: the owner holds its lock
// around every call and gives the time. Only the text of a claimed line is written
// outside of the lock.
namespace fw::logging {

class LineBuffer
{
public:
    static constexpr unsigned slots = 24;
    static constexpr size_t textSize = sizeof(Line::text);
    static constexpr unsigned importantSlots = 8;
    static constexpr size_t importantSize = 127;
    static constexpr int32_t stuckMs = 5000;    // The task of such a claim is gone.
    static constexpr uint32_t startMs = 120000; // The longest start phase.

    struct Claim
    {
        Line *line; // nullptr: the line is dropped
        uint32_t number;
    };
    // Of a text, to know it again: the same for every repeat of a message.
    struct Content
    {
        uint16_t length; // What of it is in the slot.
        uint16_t rest;   // The whole of it behind the "[millis]" in front.
        uint32_t hash;   // Of that part in the slot.
    };

    // `length` is what the formatter wanted to write. No lock: the text is the caller's.
    static Content contentOf(const char *text, size_t length)
    {
        const size_t stored = std::min(length, textSize - 1);
        size_t from = 0;
        if (stored && text[0] == '[')
            if (const void *end = std::memchr(text, ']', stored))
                from = static_cast<const char *>(end) - text + 1;
        uint32_t hash = 2166136261u; // FNV-1a
        for (size_t i = from; i < stored; ++i)
            hash = (hash ^ uint8_t(text[i])) * 16777619u;
        return {static_cast<uint16_t>(stored), static_cast<uint16_t>(std::min<size_t>(length - from, UINT16_MAX)), hash};
    }

    // Moves the indexes only. A dropped line has a number too, so that readers miss it.
    Claim claim(uint32_t nowMs)
    {
        const uint32_t number = ++last;
        started |= nowMs >= startMs;
        if (count == slots)
        {
            const Line &oldest = lines[first];
            if (!started || (!oldest.severity && !stuck(oldest, nowMs)))
                return {nullptr, number};
            first = (first + 1) % slots;
            --count;
        }
        Line &line = lines[(first + count++) % slots];
        line.number = number;
        line.atMs = nowMs;
        line.length = 0;
        line.severity = 0; // Not published.
        return {&line, number};
    }

    // After the text is written. The severity is never 0.
    void publish(const Claim &claim, const Content &content, uint8_t severity)
    {
        Line &line = *claim.line;
        if (line.number != claim.number)
            return; // It was given up and claimed again.
        line.length = content.length;
        line.times = 1;
        line.severity = severity;
        if (severity <= infoSeverity)
            keep(line, content);
    }

    // The first line after `after`, copied. False: none is ready.
    bool next(uint32_t after, uint32_t nowMs, Line &out) const
    {
        // First the important lines that have made room for others.
        const uint32_t oldest = count ? lines[first].number : 0;
        const Important *kept = nullptr;
        for (const Important &line : important)
            if (line.number > after && line.number < oldest && (!kept || line.number < kept->number))
                kept = &line;
        if (kept)
        {
            out.number = kept->number;
            out.atMs = kept->atMs;
            out.severity = kept->severity;
            out.times = kept->times;
            out.length = kept->length;
            std::memcpy(out.text, kept->text, kept->length);
            return true;
        }
        for (unsigned i = 0; i < count; ++i)
        {
            const Line &line = lines[(first + i) % slots];
            if (line.number <= after)
                continue;
            if (line.severity)
            {
                out = line;
                return true;
            }
            if (!stuck(line, nowMs))
                break;
        }
        return false;
    }

    uint32_t newest() const { return last; }
    void endStart() { started = true; }

private:
    struct Important
    {
        uint32_t number, atMs, hash;
        uint16_t rest, times;
        uint8_t length, severity;
        char text[importantSize];
    };

    // A repeat takes the place of its older copy, another line that of the oldest one.
    void keep(Line &line, const Content &content)
    {
        Important *kept = nullptr, *oldest = important;
        for (Important &one : important)
        {
            if (one.severity == line.severity && one.rest == content.rest && one.hash == content.hash)
                kept = &one;
            if (one.number < oldest->number)
                oldest = &one;
        }
        if (kept)
            line.times = kept->times < UINT16_MAX ? kept->times + 1 : kept->times;
        else
            kept = oldest;
        kept->times = line.times;
        if (line.number < kept->number)
            return; // A later line was published first.
        kept->number = line.number;
        kept->atMs = line.atMs;
        kept->hash = content.hash;
        kept->rest = content.rest;
        kept->severity = line.severity;
        kept->length = std::min<size_t>(line.length, importantSize);
        std::memcpy(kept->text, line.text, kept->length);
    }

    // The reader may have the time from before the claim.
    static bool stuck(const Line &line, uint32_t nowMs) { return static_cast<int32_t>(nowMs - line.atMs) >= stuckMs; }

    // All of it is zero at the start, so the buffer stays in the zeroed memory.
    Line lines[slots];
    Important important[importantSlots] = {};
    unsigned first = 0, count = 0;
    uint32_t last = 0;
    bool started = false; // The start phase is over.
};

} // namespace fw::logging
