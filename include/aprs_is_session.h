#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "network/retry.h"

// APRS-IS TCP handshake and line framing. No I/O, blocking waits or heap.
// https://www.aprs-is.net/Connecting.aspx
// https://www.aprs-is.net/ServerDesign.aspx
class AprsIsSession
{
public:
    enum class Event { None, Login, Verified, ReadOnly, Packet, Comment };

    bool offline() const { return phase == Phase::Offline; }
    bool verified() const { return phase == Phase::Verified; }
    bool receiving() const { return verified() || phase == Phase::ReadOnly; }
    bool matches(const char *station) const { return !strcasecmp(call, station); }
    bool canConnect(uint32_t now) const { return offline() && now - since >= retryMs; }
    // Without an answer to the login, or without a line for so long that the connection
    // must be dead: it can break without a word, and TCP then notices only a write.
    bool timedOut(uint32_t now) const
    {
        return !offline() && now - since >= (!receiving() ? 10000 : heartbeat ? silenceMs : noHeartbeatMs);
    }

    void connected(uint32_t now, const char (&station)[10])
    {
        memcpy(call, station, sizeof(call));
        phase = Phase::ServerId;
        since = now;
        used = 0;
        heartbeat = commented = false;
    }

    void failed(uint32_t now)
    {
        phase = Phase::Offline;
        since = now;
        retryMs = fw::network::nextRetryMs(retryMs);
        used = 0;
    }

    size_t login(char (&out)[128], unsigned pass, const char *version, const char *filter) const
    {
        if (phase != Phase::LoginResponse || strpbrk(filter, "\r\n"))
            return 0;
        const int n = snprintf(out, sizeof(out), "user %s pass %u vers ESP32APRS_LoRa V%s%s%s\r\n",
                               call, pass, version, *filter ? " filter " : "", filter);
        return n > 0 && (size_t)n < sizeof(out) ? (size_t)n : 0;
    }

    // The network task consumes a packet before feeding more bytes.
    char *data() { return line; }

    Event feed(char c, uint32_t now)
    {
        if (offline())
            return Event::None;
        if (c != '\n')
        {
            // Mark the entire line invalid until LF. Never parse its tail.
            if (!c || used >= sizeof(line) - 1 || (used && line[used - 1] == '\r'))
                used = sizeof(line);
            else
                line[used++] = c;
            return Event::None;
        }
        const size_t length = used;
        used = 0;
        // Any line shows that the server is there, even one that is no use here.
        if (receiving())
            since = now;
        if (length < 2 || length >= sizeof(line) || line[length - 1] != '\r')
            return Event::None;
        line[length - 1] = 0;

        if (line[0] != '#')
            return receiving() ? Event::Packet : Event::None;

        char *cursor = line + 1;
        const char *first = token(cursor);
        if (phase == Phase::ServerId)
        {
            // A banner contains a software name and version, not a logresp.
            if (*first && strcasecmp(first, "logresp") && *token(cursor))
            {
                phase = Phase::LoginResponse;
                since = now;
                return Event::Login;
            }
        }
        else if (phase == Phase::LoginResponse && !strcasecmp(first, "logresp"))
        {
            if (strcasecmp(token(cursor), call))
                return Event::Comment;
            const char *status = token(cursor);
            if (strcasecmp(token(cursor), "server") || !*token(cursor))
                return Event::Comment;
            if (!strcasecmp(status, "verified,"))
                phase = Phase::Verified;
            else if (!strcasecmp(status, "unverified,"))
                phase = Phase::ReadOnly;
            else
                return Event::Comment;
            retryMs = 0;
            since = now;
            return verified() ? Event::Verified : Event::ReadOnly;
        }
        else if (receiving())
        {
            // Lines at once are one greeting, and those far apart no heartbeat to go by.
            const uint32_t gap = now - commentAt;
            if (commented && gap >= greetingMs && gap < silenceMs)
                heartbeat = true;
            commented = true;
            commentAt = now;
        }
        return Event::Comment;
    }

private:
    // aprsc sends a comment line every 20 s, whatever else it sends. No specification asks
    // for that, so a server without it may be quiet for as long as the filter lets nothing by.
    // Only two comment lines after the login, some time apart, show that there is one.
    static constexpr uint32_t silenceMs = 120000;
    static constexpr uint32_t noHeartbeatMs = 1800000;
    static constexpr uint32_t greetingMs = 5000;
    enum class Phase { Offline, ServerId, LoginResponse, Verified, ReadOnly };
    Phase phase = Phase::Offline;
    uint32_t since = 0; // the phase began, or the last line after the login
    uint32_t retryMs = 0;
    bool heartbeat = false, commented = false;
    uint32_t commentAt = 0; // the last comment line after the login
    size_t used = 0;
    char call[10];
    char line[512]; // 510 content bytes plus CRLF

    static char *token(char *&cursor)
    {
        while (*cursor == ' ' || *cursor == '\t')
            ++cursor;
        char *start = cursor;
        while (*cursor && *cursor != ' ' && *cursor != '\t')
            ++cursor;
        if (*cursor)
            *cursor++ = 0;
        return start;
    }
};
