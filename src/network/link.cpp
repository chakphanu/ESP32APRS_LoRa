#include "link.h"

#include "app/memory_ledger.h"
#include <Arduino.h>
#include <sys/select.h>
#include "igate_identity.h"
#include "network/aprs_is.h"
#include "parse_aprs.h"

namespace fw::network {

AprsIsLink aprsClient;
[[maybe_unused]] static const bool noted =
    (fw::memory::noteMemory("APRS-IS client", fw::memory::Kind::Fixed, sizeof(aprsClient)), true);

// lwIP calls a socket writable when more than two segments fit into its send buffer and
// fewer than eight writes wait for their ACK. A line then goes in at once, while
// NetworkClient::write() alone would try for ten seconds.
static bool hasRoom(int socket)
{
    if (socket < 0)
        return false;
    fd_set set;
    FD_ZERO(&set);
    FD_SET(socket, &set);
    timeval wait{0, 0};
    return select(socket + 1, nullptr, &set, nullptr, &wait) > 0;
}

// A mobile link that stalls for a moment is full too, so only a long time without room
// tells that the server takes nothing any more.
static constexpr uint32_t fullLimitMs = 10000;

void AprsIsLink::close(AprsIsState why)
{
    full = false;
    active = Event::None;
    reason = why;
    socket.stop();
    session.failed(millis());
    fw::memory::noteMemory("APRS-IS connection", fw::memory::Kind::Estimate, 0);
}

AprsIsLink::Event AprsIsLink::service()
{
    if (stopRequested || !config.igate_en)
    {
        active = Event::None;
        stopRequested = false;
        if (!session.offline())
            close(AprsIsState::Connecting);
        return Event::None;
    }

    char call[10] = {};
    const bool valid = formatIgateCall(call, config.igate_mycall, config.igate_ssid);
    if (session.offline())
    {
        if (session.canConnect(millis()))
        {
            port = config.aprs_port;
            memcpy(host, config.igate_host, sizeof(host));
            memcpy(filter, config.igate_filter, sizeof(filter));
            bool connected = valid && memchr(host, 0, sizeof(host)) && memchr(filter, 0, sizeof(filter));
            if (connected)
            {
                const fw::memory::Estimate estimate("APRS-IS connection");
                connected = socket.connect(host, port, 3000);
            }
            if (!connected)
            {
                close(valid ? AprsIsState::NoServer : AprsIsState::BadCall);
                return Event::None;
            }
            socket.setNoDelay(true);
            reason = AprsIsState::Connecting;
            session.connected(millis(), call);
        }
        return Event::None;
    }
    // Nobody tells of a change of these settings.
    if (!valid || !session.matches(call) || port != config.aprs_port ||
        strncmp(host, config.igate_host, sizeof(host)) ||
        strncmp(filter, config.igate_filter, sizeof(filter)))
    {
        close(valid ? AprsIsState::Connecting : AprsIsState::BadCall);
        return Event::None;
    }
    // This task can come back late from other work: lines may then wait here unread.
    const bool silent = session.timedOut(millis()) && !(session.receiving() && socket.available() > 0);
    if (silent || !socket.connected())
    {
        close(silent && !session.receiving() ? AprsIsState::NoAnswer : AprsIsState::Lost);
        return Event::None;
    }

    const uint32_t now = millis();
    if (full)
    {
        if (hasRoom(socket.fd()))
            full = false;
        else if (now - fullSince >= fullLimitMs)
        {
            close(AprsIsState::Lost);
            return Event::None;
        }
    }
    // At most one wire line per tick. Never block waiting for a newline.
    int available = socket.available();
    for (int i = 0; i < available && i < 512; ++i)
    {
        const int c = socket.read();
        if (c < 0)
            break;
        const Event event = session.feed((char)c, now);
        if (event == Event::None)
            continue;
        if (event == Event::Login)
        {
            char login[128];
            const size_t length = session.login(login, aprsParse.passCode(config.igate_mycall),
                                                VERSION VERSION_BUILD, filter);
            if (stopRequested || !length || socket.write((const uint8_t *)login, length) != length)
                close(AprsIsState::Lost);
        }
        else if (event == Event::Verified || event == Event::ReadOnly)
        {
            active = event;
        }
        return event;
    }
    return Event::None;
}

void AprsIsLink::stop() { stopRequested = true; }

// Mode B must never delete a task while it owns the client mutex.
// Defer sleep to the next check if a socket operation is still running.
bool AprsIsLink::stopNetworkTask(TaskHandle_t &task)
{
    stop();
    if (xSemaphoreTake(mutex, 0) != pdTRUE)
        return false;
    if (task)
    {
        vTaskDelete(task);
        task = nullptr;
    }
    close(AprsIsState::Connecting);
    xSemaphoreGive(mutex);
    return true;
}

// Existing queue producers use connected() to decide if they can uplink.
bool AprsIsLink::connected() const
{
    return config.igate_en && !stopRequested && active == Event::Verified;
}

bool AprsIsLink::receiving() const
{
    return config.igate_en && !stopRequested && active != Event::None;
}

AprsIsState AprsIsLink::state() const
{
    if (!config.igate_en)
        return AprsIsState::Off;
    const Event now = active;
    return stopRequested || now == Event::None ? reason.load()
         : now == Event::Verified             ? AprsIsState::Verified
                                              : AprsIsState::ReadOnly;
}

AprsIsLink::Event AprsIsLink::poll(char (&raw)[300])
{
    if (xSemaphoreTake(mutex, 0) != pdTRUE)
        return Event::None;
    Event event = service();
    if (event == Event::Packet)
    {
        const size_t len = strlen(session.data());
        // Do not feed a clipped line or a suffix into the TNC2 parser.
        if (len < sizeof(raw))
            memcpy(raw, session.data(), len + 1);
        else
            event = Event::None;
    }
    xSemaphoreGive(mutex);
    return event;
}

// The age limit of a packet ends here: TCP repeats a line until it is acknowledged, and the
// socket does not say how long one has waited. A line written before the link goes silent can
// thus arrive as late as the silence lasts, up to the two minutes after which it is closed.
// While the send buffer is full nothing is written and nothing waits here: the caller keeps
// the line or counts it as dropped, and poll() ends a link that stays full.
bool AprsIsLink::writeLine(const char *data, size_t len)
{
    if (!len || len > 510 || memchr(data, '\r', len) || memchr(data, '\n', len) ||
        !connected() || xSemaphoreTake(mutex, pdMS_TO_TICKS(50)) != pdTRUE)
        return false;
    bool sent = false;
    if (connected() && socket.connected())
    {
        memcpy(wire, data, len);
        memcpy(wire + len, "\r\n", 2);
        if (hasRoom(socket.fd()))
        {
            full = false;
            // One write: after the first of two the socket may not be writable any more.
            sent = socket.write((const uint8_t *)wire, len + 2) == len + 2;
            if (!sent)
                stop();
        }
        else if (!full)
        {
            full = true;
            fullSince = millis();
        }
    }
    xSemaphoreGive(mutex);
    return sent;
}

bool AprsIsLink::writeLine(const char *text) { return writeLine(text, strlen(text)); }

} // namespace fw::network

using fw::network::aprsClient;

bool aprsFeedActive() { return aprsClient.receiving(); }
AprsIsState aprsIsState() { return aprsClient.state(); }
bool aprsUplinkActive() { return aprsClient.connected(); }
bool aprsWriteLine(const char *text) { return aprsClient.writeLine(text); }
bool aprsWriteLine(const char *data, size_t len) { return aprsClient.writeLine(data, len); }
