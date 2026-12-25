// Sends the log lines to the server of the user. Every task puts its lines in the buffer,
// taskNetwork alone owns the socket. Nothing here logs, or a line would feed itself.
#include "network/syslog.h"

#include "config.h"
#include "config_persistence.h"
#include "syslog_buffer.h"
#include "syslog_format.h"

#include <Arduino.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <sys/time.h>

extern "C" int log_printfv(const char *format, va_list arg); // esp32-hal-uart.c

namespace {

using fw::syslog::LineBuffer;

LineBuffer lines;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
char message[320]; // One datagram, of taskNetwork alone.

void capture(const char *format, va_list arg)
{
    const uint8_t limit = lines.limit();
    if (!limit || xPortInIsrContext())
        return;
    const uint8_t severity = fw::syslog::severityOf(format);
    if (severity > limit)
        return;
    const uint32_t now = millis();
    portENTER_CRITICAL(&mux);
    const LineBuffer::Claim claim = lines.claim(now);
    portEXIT_CRITICAL(&mux);
    if (!claim.line)
        return;
    // Into the buffer at once: no second buffer on the stack of the caller.
    const int length = vsnprintf(claim.line->text, sizeof(claim.line->text), format, arg);
    claim.line->length = length < 0 ? 0 : std::min<size_t>(length, sizeof(claim.line->text) - 1);
    claim.line->severity = severity;
    lines.publish(claim);
}

class Sender
{
public:
    void service(bool linkUp);

private:
    static constexpr unsigned perPass = 4;
    static constexpr uint32_t retryMs = 60000;
    static constexpr time_t clockSet = 1700000000; // Below this the clock was never set.

    struct Settings
    {
        bool enable;
        uint8_t level;
        uint16_t port;
        char server[sizeof(Configuration::syslog_server)];
        char host[sizeof(Configuration::host_name)];
    };

    void load();
    bool open();
    void close();
    void discard();
    void sendLines();
    bool send(uint8_t severity, uint32_t atMs, const char *text, size_t length);
    void remove();

    Settings settings{};
    sockaddr_in address{};
    uint32_t generation = 0, failedMs = 0, lost = 0;
    int sock = -1;
    bool loaded = false, resolved = false, failed = false;
};

void Sender::load()
{
    if (loaded && generation == fw::settings::generation())
        return;
    Settings next;
    {
        const fw::settings::Read read;
        if (!read)
            return; // An edit is under way. Try on the next pass.
        generation = fw::settings::generation();
        next.enable = config.en_syslog;
        next.level = config.syslog_level;
        next.port = config.syslog_port;
        memcpy(next.server, config.syslog_server, sizeof(next.server));
        memcpy(next.host, config.host_name, sizeof(next.host));
    }
    next.server[sizeof(next.server) - 1] = '\0';
    next.host[sizeof(next.host) - 1] = '\0';
    if (!loaded || next.enable != settings.enable || next.port != settings.port || strcmp(next.server, settings.server))
    {
        close();
        resolved = failed = false;
    }
    settings = next;
    loaded = true;
    lines.capture(settings.enable ? fw::syslog::limitOf(settings.level) : 0);
}

bool Sender::open()
{
    if (sock >= 0)
        return true;
    if (!resolved)
    {
        if (!settings.server[0] || (failed && millis() - failedMs < retryMs))
            return false;
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo *found = nullptr;
        if (lwip_getaddrinfo(settings.server, nullptr, &hints, &found) != 0 || !found)
        {
            failed = true;
            failedMs = millis();
            return false;
        }
        memcpy(&address, found->ai_addr, sizeof(address));
        address.sin_port = htons(settings.port);
        lwip_freeaddrinfo(found);
        resolved = true;
        failed = false;
    }
    sock = lwip_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    return sock >= 0;
}

void Sender::close()
{
    if (sock >= 0)
        lwip_close(sock);
    sock = -1;
}

void Sender::remove()
{
    portENTER_CRITICAL(&mux);
    lines.pop();
    portEXIT_CRITICAL(&mux);
}

// Empties the buffer while the log is off.
void Sender::discard()
{
    for (;;)
    {
        portENTER_CRITICAL(&mux);
        const LineBuffer::Next next = lines.peek(millis());
        if (next.line)
            lines.pop();
        portEXIT_CRITICAL(&mux);
        if (!next.line && !next.lost)
            break;
    }
    lost = 0;
}

// False: the network did not take it.
bool Sender::send(uint8_t severity, uint32_t atMs, const char *text, size_t length)
{
    timeval now{};
    gettimeofday(&now, nullptr);
    int64_t unixMs = -1;
    if (now.tv_sec > clockSet)
        unixMs = int64_t(now.tv_sec) * 1000 + now.tv_usec / 1000 - uint32_t(millis() - atMs);
    const size_t size = fw::syslog::formatMessage(message, sizeof(message), severity, unixMs, settings.host, text, length);
    return !size || lwip_sendto(sock, message, size, MSG_DONTWAIT, reinterpret_cast<const sockaddr *>(&address),
                                sizeof(address)) >= 0;
}

void Sender::sendLines()
{
    for (unsigned sent = 0; sent < perPass;)
    {
        portENTER_CRITICAL(&mux);
        const LineBuffer::Next next = lines.peek(millis());
        portEXIT_CRITICAL(&mux);
        lost += next.lost;
        if (lost)
        {
            char text[40];
            const int length = snprintf(text, sizeof(text), "[syslog] %lu lines lost", static_cast<unsigned long>(lost));
            if (!send(fw::syslog::warningSeverity, millis(), text, length))
                return;
            lost = 0;
            ++sent;
            continue;
        }
        if (!next.line)
            return;
        // Lines from before the settings were known may be above the level.
        if (next.line->severity <= fw::syslog::limitOf(settings.level))
        {
            if (!send(next.line->severity, next.line->atMs, next.line->text, next.line->length))
                return; // It stays for the next pass.
            ++sent;
        }
        remove();
    }
}

void Sender::service(bool linkUp)
{
    load();
    if (!loaded)
        return;
    if (!settings.enable)
    {
        discard();
        return;
    }
    if (!linkUp)
    {
        close();
        failed = false;
        return;
    }
    if (open())
        sendLines();
}

Sender sender;

} // namespace

// The linker gives this every call of log_printf() (--wrap). The serial line is that of the core.
extern "C" int __wrap_log_printf(const char *format, ...)
{
    va_list arg, copy;
    va_start(arg, format);
    va_copy(copy, arg);
    const int length = log_printfv(format, arg);
    capture(format, copy);
    va_end(copy);
    va_end(arg);
    return length;
}

namespace fw::network {

void syslogService(bool linkUp) { sender.service(linkUp); }

} // namespace fw::network
