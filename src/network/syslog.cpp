// Sends the lines of app/log_lines.h to the server of the user. taskNetwork alone owns the
// socket. Nothing here logs, or a line would feed itself.
#include "network/syslog.h"

#include "app/log_lines.h"
#include "config.h"
#include "config_persistence.h"
#include "syslog_format.h"

#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <sys/time.h>

namespace {

fw::logging::Line line; // A copy, of taskNetwork alone.
char message[320];      // One datagram, the same.

class Sender
{
public:
    void service(bool linkUp);

private:
    static constexpr unsigned perPass = 4;
    static constexpr unsigned readPerPass = 64; // Also of the lines above the level.
    static constexpr uint32_t retryMs = 60000;
    static constexpr time_t clockSet = 1700000000; // Below this the clock was never set.

    struct Settings
    {
        bool enable, page;
        uint8_t level;
        uint16_t port;
        char server[sizeof(Configuration::syslog_server)];
        char host[sizeof(Configuration::host_name)];
    };

    void load();
    bool open();
    void close();
    void sendLines();
    bool send(uint8_t severity, uint32_t atMs, const char *text, size_t length);

    Settings settings{};
    sockaddr_in address{};
    uint32_t generation = 0, failedMs = 0, lost = 0;
    uint32_t cursor = 0; // The number of the last line that is done.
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
        next.page = config.syslog_log_page;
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
    // Turned on while the device runs. Only the next start gives the buffer back.
    if (settings.enable || settings.page)
        fw::logging::start();
}

bool Sender::open()
{
    if (sock >= 0)
        return true;
    if (!settings.server[0] || (failed && millis() - failedMs < retryMs))
        return false;
    if (!resolved)
    {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo *found = nullptr;
        if (lwip_getaddrinfo(settings.server, nullptr, &hints, &found) == 0 && found)
        {
            memcpy(&address, found->ai_addr, sizeof(address));
            address.sin_port = htons(settings.port);
            lwip_freeaddrinfo(found);
            resolved = true;
        }
    }
    if (resolved)
        sock = lwip_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    failed = sock < 0;
    if (failed)
        failedMs = millis();
    return !failed;
}

void Sender::close()
{
    if (sock >= 0)
        lwip_close(sock);
    sock = -1;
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
    for (unsigned sent = 0, read = 0; sent < perPass && read < readPerPass; ++read)
    {
        const bool found = fw::logging::next(cursor, line);
        if (found)
        {
            lost += line.number - cursor - 1;
            cursor = line.number - 1;
        }
        const bool wanted = found && line.severity <= fw::syslog::limitOf(settings.level);
        if (lost && (wanted || !found))
        {
            char text[40];
            const int length = snprintf(text, sizeof(text), "[syslog] %lu lines lost", static_cast<unsigned long>(lost));
            if (!send(fw::logging::warningSeverity, millis(), text, length))
                return;
            lost = 0;
            ++sent;
            continue; // The line comes again.
        }
        if (!found)
            return fw::logging::endStart(); // Caught up.
        if (wanted)
        {
            if (!send(line.severity, line.atMs, line.text, line.length))
                return; // It stays for the next pass.
            ++sent;
        }
        cursor = line.number;
    }
}

void Sender::service(bool linkUp)
{
    load();
    if (!loaded)
        return;
    if (!settings.enable)
    {
        // Nothing waits: once it is on, only the lines from then on go out.
        fw::logging::endStart();
        cursor = fw::logging::newest();
        lost = 0;
        return;
    }
    if (!linkUp)
    {
        close();
        resolved = failed = false;
        return;
    }
    if (open())
        sendLines();
}

Sender sender;

} // namespace

namespace fw::network {

void syslogService(bool linkUp) { sender.service(linkUp); }

} // namespace fw::network
