// The log over the network: the buffer, the format, and the sender with a server on loopback.
#include "config.h"
#include "config_persistence.h"
#include "network/syslog.h"
#include "syslog_buffer.h"
#include "syslog_format.h"

#include <Arduino.h>
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <memory>
#include <mutex>
#include <string>
#include <sys/time.h>
#include <thread>
#include <unistd.h>
#include <vector>

using fw::network::syslogService;
using namespace fw::syslog;

// ---- the device that the sender sees --------------------------------------------------

Configuration config;

namespace {
std::atomic<uint32_t> now{1000};
uint32_t settingsGeneration = 0;
bool editing = false, inIsr = false;
timeval wall{1800000000, 250000};
int sendError = 0, openSockets = 0, lookups = 0, reads = 0;
std::string serial;
} // namespace

uint32_t millis() { return now; }
bool xPortInIsrContext() { return inIsr; }
uint32_t fw::settings::generation() { return settingsGeneration; }
fw::settings::Read::operator bool() const
{
    ++reads;
    return !editing;
}
extern "C" int __wrap_gettimeofday(timeval *out, void *)
{
    *out = wall;
    return 0;
}
extern "C" int log_printfv(const char *format, va_list arguments)
{
    char text[600];
    const int length = vsnprintf(text, sizeof(text), format, arguments);
    serial += text;
    return length;
}
extern "C" int __wrap_log_printf(const char *format, ...);

int lwip_socket(int domain, int type, int protocol)
{
    ++openSockets;
    return socket(domain, type, protocol);
}
int lwip_close(int s)
{
    --openSockets;
    return close(s);
}
ssize_t lwip_sendto(int s, const void *data, size_t size, int flags, const sockaddr *to, socklen_t length)
{
    assert(flags & MSG_DONTWAIT);
    if (sendError)
    {
        errno = sendError;
        return -1;
    }
    return sendto(s, data, size, flags, to, length);
}
int lwip_getaddrinfo(const char *node, const char *service, const addrinfo *hints, addrinfo **found)
{
    ++lookups;
    // Loopback only: no name of this test is looked up outside.
    if (strcmp(node, "127.0.0.1"))
        return EAI_NONAME;
    return getaddrinfo(node, service, hints, found);
}
void lwip_freeaddrinfo(addrinfo *found) { freeaddrinfo(found); }

// ---- the server -----------------------------------------------------------------------

namespace {

int server = -1;

uint16_t listenOnLoopback()
{
    server = socket(AF_INET, SOCK_DGRAM, 0);
    assert(server >= 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(server, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
    socklen_t length = sizeof(address);
    assert(getsockname(server, reinterpret_cast<sockaddr *>(&address), &length) == 0);
    return ntohs(address.sin_port);
}

std::vector<std::string> received()
{
    std::vector<std::string> out;
    char data[600];
    for (ssize_t size; (size = recv(server, data, sizeof(data), MSG_DONTWAIT)) >= 0;)
        out.emplace_back(data, size);
    return out;
}

bool ends(const std::string &line, const std::string &end)
{
    return line.size() >= end.size() && line.compare(line.size() - end.size(), end.size(), end) == 0;
}

// As the macros of the core write a line: the letter is a part of the format.
void logged(char letter, const char *text)
{
#define LINE(letter) "[%6u][" letter "][test.cpp:%d] run(): %s\r\n"
    const char *format = letter == 'E' ? LINE("E") : letter == 'W' ? LINE("W") : letter == 'I' ? LINE("I") : LINE("D");
#undef LINE
    __wrap_log_printf(format, unsigned(millis()), 7, text);
}

void changed() { ++settingsGeneration; }

// ---- the buffer -----------------------------------------------------------------------

void put(LineBuffer &buffer, const char *text, uint32_t atMs)
{
    const auto claim = buffer.claim(atMs);
    if (!claim.line)
        return;
    claim.line->length = snprintf(claim.line->text, sizeof(claim.line->text), "%s", text);
    buffer.publish(claim);
}

std::string take(LineBuffer &buffer, uint32_t atMs, uint32_t &lost)
{
    const auto next = buffer.peek(atMs);
    lost = next.lost;
    if (!next.line)
        return {};
    const std::string text(next.line->text, next.line->length);
    buffer.pop();
    return text;
}

void testOrderAndFull()
{
    const auto owned = std::make_unique<LineBuffer>();
    LineBuffer &buffer = *owned;
    uint32_t lost = 0;
    assert(buffer.limit() == 7 && take(buffer, 0, lost).empty() && !lost);
    // Several rounds, so that the indexes go around.
    for (int round = 0; round < 3; ++round)
    {
        for (int i = 0; i < 10; ++i)
            put(buffer, std::to_string(i).c_str(), 0);
        for (int i = 0; i < 10; ++i)
            assert(take(buffer, 0, lost) == std::to_string(i) && !lost);
    }

    // Full: the old lines stay, the new ones are counted and told in their place.
    for (unsigned i = 0; i < LineBuffer::slots + 3; ++i)
        put(buffer, std::to_string(i).c_str(), 0);
    assert(take(buffer, 0, lost) == "0" && !lost);
    put(buffer, "after", 0);
    for (unsigned i = 1; i < LineBuffer::slots; ++i)
        assert(take(buffer, 0, lost) == std::to_string(i) && !lost);
    assert(take(buffer, 0, lost) == "after" && lost == 3);
    assert(take(buffer, 0, lost).empty() && !lost);

    // Without a line after them they are told when the buffer is empty.
    for (unsigned i = 0; i < LineBuffer::slots + 2; ++i)
        put(buffer, "x", 0);
    for (unsigned i = 0; i < LineBuffer::slots; ++i)
        assert(take(buffer, 0, lost) == "x" && !lost);
    assert(take(buffer, 0, lost).empty() && lost == 2);
    assert(take(buffer, 0, lost).empty() && !lost);
}

// The task of a claim was deleted: given up after 5 s, also across the wrap of millis().
void testStuck(uint32_t start)
{
    const auto owned = std::make_unique<LineBuffer>();
    LineBuffer &buffer = *owned;
    uint32_t lost = 0;
    const auto stuck = buffer.claim(start);
    put(buffer, "behind", start + 1);
    assert(take(buffer, start, lost).empty() && !lost);
    // The reader may have the time from before the claim.
    assert(take(buffer, start - 1, lost).empty() && !lost);
    assert(take(buffer, start + 4999, lost).empty() && !lost);
    assert(take(buffer, start + 5000, lost) == "behind" && lost == 1);

    // A late publish does not touch the line that has the place now.
    for (unsigned i = 1; i < LineBuffer::slots - 1; ++i)
        put(buffer, "x", start);
    for (unsigned i = 1; i < LineBuffer::slots - 1; ++i)
        assert(take(buffer, start, lost) == "x");
    const auto again = buffer.claim(start);
    assert(again.line == stuck.line);
    buffer.publish(stuck);
    assert(take(buffer, start, lost).empty() && !lost);
    buffer.publish(again);
    assert(buffer.peek(start).line == again.line);
}

void testThreads()
{
    const auto owned = std::make_unique<LineBuffer>();
    LineBuffer &buffer = *owned;
    std::mutex lock;
    constexpr int each = 4000;
    std::atomic<int> running{2};
    const auto produce = [&](char name) {
        for (int i = 0; i < each; ++i)
        {
            lock.lock();
            const auto claim = buffer.claim(0);
            lock.unlock();
            if (!claim.line)
            {
                std::this_thread::yield();
                continue;
            }
            claim.line->length = snprintf(claim.line->text, sizeof(claim.line->text), "%c %d %d", name, i, i);
            buffer.publish(claim);
        }
        --running;
    };
    std::thread one(produce, 'a'), two(produce, 'b');
    int lines = 0, lostLines = 0, last[2] = {-1, -1};
    for (;;)
    {
        const bool done = !running;
        lock.lock();
        const auto next = buffer.peek(0);
        lock.unlock();
        lostLines += next.lost;
        if (!next.line)
        {
            if (done && !next.lost)
                break;
            std::this_thread::yield();
            continue;
        }
        char name;
        int first, second;
        assert(sscanf(next.line->text, "%c %d %d", &name, &first, &second) == 3 && first == second);
        assert(first > last[name - 'a']);
        last[name - 'a'] = first;
        ++lines;
        lock.lock();
        buffer.pop();
        lock.unlock();
    }
    one.join();
    two.join();
    assert(lines + lostLines == 2 * each);
}

// ---- the format -----------------------------------------------------------------------

std::string message(uint8_t severity, int64_t unixMs, const char *host, const std::string &text, size_t capacity = 320)
{
    std::vector<char> out(capacity + 1, '!');
    const size_t size = formatMessage(out.data(), capacity, severity, unixMs, host, text.data(), text.size());
    assert(out[capacity] == '!' && size < capacity);
    return std::string(out.data(), size);
}

void testFormat()
{
    assert(severityOf("[  12][E][a.cpp:1] f(): x") == 3 && severityOf("[%6u][W][%s:%u] %s(): ") == 4);
    assert(severityOf("[%6u][I][%s:%u]") == 6 && severityOf("[%6u][D][%s:%u]") == 7 && severityOf("[%6u][V][%s:%u]") == 7);
    for (const char *other : {"", "%s", "plain text", "[x][Q] y", "]", "][", "][E", "a ][ b"})
        assert(severityOf(other) == 6);
    assert(limitOf(0) == 3 && limitOf(1) == 4 && limitOf(2) == 6 && limitOf(3) == 7 && limitOf(9) == 7);

    assert(message(3, 1800000000123, "igate", "fn(): text\r\n") ==
           "<131>1 2027-01-15T08:00:00.123Z igate ESP32APRS - - - fn(): text");
    assert(message(7, -1, "my own\tstation\xc3\xa9", "a\tb\x1b[0m\x7f\r\n") ==
           "<135>1 - my-own-station-- ESP32APRS - - - a b [0m ");
    assert(message(6, -1, "", "x") == "<134>1 - ESP32APRS ESP32APRS - - - x");
    // Bytes above ASCII stay, so that Thai arrives.
    assert(ends(message(4, -1, "h", "\xe0\xb8\x81"), "- - - \xe0\xb8\x81"));
    assert(message(6, -1, "h", "\r\n").empty() && message(6, -1, "h", "").empty());
    const std::string whole = message(6, -1, "h", "0123456789");
    for (size_t capacity = 1; capacity <= whole.size() + 1; ++capacity)
        assert(message(6, -1, "h", "0123456789", capacity) == whole.substr(0, capacity - 1));
}

// ---- the sender -----------------------------------------------------------------------

void testSender()
{
    const uint16_t port = listenOnLoopback();
    // The serial line and the result are those of the core.
    const int length = __wrap_log_printf("[%6u][I][boot.cpp:%d] setup(): %s %d\r\n", 5u, 9, "start", 1);
    assert(serial == "[     5][I][boot.cpp:9] setup(): start 1\r\n" && length == int(serial.size()));

    // An interrupt has the serial line only.
    inIsr = true;
    logged('E', "from an interrupt");
    inIsr = false;
    assert(serial.find("from an interrupt") != std::string::npos);
    logged('D', "boot detail");

    // Before the first read of the settings all is kept, and an edit delays the read.
    editing = true;
    syslogService(true);
    logged('E', "while an edit runs");
    assert(openSockets == 0 && lookups == 0);
    editing = false;

    config.en_syslog = true;
    config.syslog_level = 2; // info: the boot line of the debug level does not go out.
    config.syslog_port = port;
    strcpy(config.syslog_server, "127.0.0.1");
    now = 3000;
    syslogService(false);
    assert(openSockets == 0 && lookups == 0 && received().empty());

    syslogService(true);
    std::vector<std::string> got = received();
    assert(openSockets == 1 && lookups == 1 && got.size() == 2);
    // 2000 ms old, at 08:00:00.250.
    assert(got[0] == "<134>1 2027-01-15T07:59:58.250Z test-station ESP32APRS - - - [     5][I][boot.cpp:9] setup(): start 1");
    assert(got[1].rfind("<131>1 2027-01-15T07:59:58.250Z ", 0) == 0 && ends(got[1], "run(): while an edit runs"));

    // The level also counts at the capture. The settings are read only when they have changed.
    const int readsBefore = reads;
    logged('D', "too detailed");
    logged('I', "information");
    syslogService(true);
    got = received();
    assert(got.size() == 1 && ends(got[0], "run(): information") && reads == readsBefore && lookups == 1);

    // Four lines in a pass, in their order.
    for (int i = 0; i < 6; ++i)
        logged('W', std::to_string(i).c_str());
    syslogService(true);
    got = received();
    assert(got.size() == 4 && ends(got[0], ": 0") && ends(got[3], ": 3"));
    syslogService(true);
    got = received();
    assert(got.size() == 2 && ends(got[1], ": 5"));

    // Without memory the line stays for the next pass.
    logged('W', "kept");
    sendError = ENOMEM;
    syslogService(true);
    syslogService(true);
    assert(received().empty());
    sendError = 0;
    syslogService(true);
    got = received();
    assert(got.size() == 1 && ends(got[0], ": kept"));

    // Without an uplink the lines stay and the socket goes. A full buffer is told after them.
    syslogService(false);
    assert(openSockets == 0);
    for (unsigned i = 0; i < LineBuffer::slots + 5; ++i)
        logged('W', std::to_string(i).c_str());
    for (unsigned i = 0; i < 10; ++i)
        syslogService(true);
    got = received();
    assert(openSockets == 1 && lookups == 1 && got.size() == LineBuffer::slots + 1);
    assert(ends(got[0], ": 0") && ends(got[LineBuffer::slots - 1], ": " + std::to_string(LineBuffer::slots - 1)));
    assert(got.back().rfind("<132>1 ", 0) == 0 && ends(got.back(), "- - - [syslog] 5 lines lost"));

    // A long line is cut to the size of a slot.
    logged('E', std::string(600, 'a').c_str());
    syslogService(true);
    got = received();
    assert(got.size() == 1 && ends(got[0], "aaaa"));
    assert(got[0].size() - got[0].find("- - - ") - 6 == LineBuffer::textSize - 1);

    // A line of the start of millis() again, and a clock that was never set.
    now = 0xffffff00u;
    logged('E', "before the wrap");
    now = 0x100;
    syslogService(true);
    got = received();
    assert(got.size() == 1 && got[0].rfind("<131>1 2027-01-15T07:59:59.738Z ", 0) == 0);
    wall = {100, 0};
    logged('E', "no clock");
    syslogService(true);
    got = received();
    assert(got.size() == 1 && got[0].rfind("<131>1 - test-station ", 0) == 0);

    // Off: nothing is captured, and what waits is dropped.
    logged('E', "waits");
    config.en_syslog = false;
    changed();
    syslogService(true);
    assert(openSockets == 0);
    logged('E', "while off");
    assert(serial.find("while off") != std::string::npos);
    config.en_syslog = true;
    changed();
    syslogService(true);
    assert(received().empty() && openSockets == 1);
    logged('E', "on again");
    syslogService(true);
    got = received();
    assert(got.size() == 1 && ends(got[0], ": on again"));

    // A name that is not known is looked up again after a minute, not in every pass.
    strcpy(config.syslog_server, "nowhere.invalid");
    changed();
    now = 100000;
    lookups = 0;
    logged('E', "for later");
    syslogService(true);
    now += 59999;
    syslogService(true);
    assert(lookups == 1 && openSockets == 0 && received().empty());
    now += 1;
    syslogService(true);
    assert(lookups == 2);
    // A change of another setting does not look it up again, a new name at once.
    changed();
    syslogService(true);
    assert(lookups == 2);
    strcpy(config.syslog_server, "127.0.0.1");
    changed();
    syslogService(true);
    got = received();
    assert(lookups == 3 && got.size() == 1 && ends(got[0], ": for later"));

    // Without a server nothing is asked.
    config.syslog_server[0] = 0;
    changed();
    syslogService(true);
    assert(lookups == 3 && openSockets == 0);
    close(server);
}

} // namespace

int main()
{
    testOrderAndFull();
    testStuck(1000);
    testStuck(0xfffffff0u);
    testThreads();
    testFormat();
    testSender();
    puts("Syslog buffer, format and sender passed");
}
