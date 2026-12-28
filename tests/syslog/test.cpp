// The log over the network: the history, the format, and the sender with a server on loopback.
#include "app/log_lines.h"
#include "config.h"
#include "config_persistence.h"
#include "log_buffer.h"
#include "network/syslog.h"
#include "syslog_format.h"

#include <Arduino.h>
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <esp_heap_caps.h>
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
using namespace fw::logging;
using namespace fw::syslog;

// ---- the device that the sender sees --------------------------------------------------

Configuration config;

namespace {
std::atomic<uint32_t> now{1000};
uint32_t settingsGeneration = 0;
bool editing = false, inIsr = false;
timeval wall{1800000000, 250000};
int sendError = 0, openSockets = 0, lookups = 0, reads = 0;
int socketAttempts = 0;
bool socketUnavailable = false;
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
    ++socketAttempts;
    if (socketUnavailable)
    {
        errno = ENOMEM;
        return -1;
    }
    const int fd = socket(domain, type, protocol);
    if (fd >= 0)
        ++openSockets;
    return fd;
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

// ---- the history ----------------------------------------------------------------------

using History = std::unique_ptr<LineBuffer>;

void put(LineBuffer &buffer, const std::string &text, uint32_t atMs = 0, uint8_t severity = debugSeverity)
{
    const auto claim = buffer.claim(atMs);
    if (!claim.line)
        return;
    const int length = snprintf(claim.line->text, sizeof(claim.line->text), "%s", text.c_str());
    buffer.publish(claim, LineBuffer::contentOf(claim.line->text, length), severity);
}

// A reader with a cursor of its own: the text of the next line, and how many it has missed.
struct Reader
{
    const LineBuffer &buffer;
    uint32_t cursor = 0, missed = 0;
    Line line{};

    std::string take(uint32_t atMs = 0)
    {
        missed = 0;
        if (!buffer.next(cursor, atMs, line))
            return {};
        assert(line.number > cursor);
        missed = line.number - cursor - 1;
        cursor = line.number;
        return std::string(line.text, line.length);
    }
};

void testOrderAndReaders()
{
    const History buffer = std::make_unique<LineBuffer>();
    Reader one{*buffer}, two{*buffer};
    assert(buffer->newest() == 0 && one.take().empty());
    // Several rounds, so that the indexes go around. Reading takes nothing away.
    for (int round = 0; round < 3; ++round)
    {
        for (int i = 0; i < 8; ++i)
            put(*buffer, std::to_string(round * 8 + i), 100 + i);
        for (int i = 0; i < 8; ++i)
        {
            assert(one.take() == std::to_string(round * 8 + i) && !one.missed);
            assert(one.line.number == unsigned(round * 8 + i + 1) && one.line.atMs == 100u + i && one.line.severity == 7);
        }
        assert(one.take().empty());
    }
    assert(buffer->newest() == 24);
    for (int i = 0; i < 24; ++i)
        assert(two.take() == std::to_string(i) && !two.missed);
    assert(two.take().empty() && !two.missed);
}

// Until the owner ends it, or for 120 s, the first lines stay.
void testStartPhase(bool byTime)
{
    const History buffer = std::make_unique<LineBuffer>();
    Reader reader{*buffer};
    for (unsigned i = 0; i < LineBuffer::slots + 3; ++i)
        put(*buffer, std::to_string(i), LineBuffer::startMs - 1);
    for (unsigned i = 0; i < LineBuffer::slots; ++i)
        assert(reader.take() == std::to_string(i) && !reader.missed);
    // The dropped lines have numbers, which the next line shows.
    assert(reader.take().empty() && buffer->newest() == LineBuffer::slots + 3);
    if (!byTime)
        buffer->endStart();
    const uint32_t at = byTime ? LineBuffer::startMs : 1;
    put(*buffer, "after", at);
    assert(reader.take() == "after" && reader.missed == 3);
    // It stays over, also when millis() is low again.
    put(*buffer, "later", 1);
    assert(reader.take() == "later" && !reader.missed);
    Reader late{*buffer};
    assert(late.take() == "2" && late.missed == 2);
}

void testOverwrite()
{
    const History buffer = std::make_unique<LineBuffer>();
    buffer->endStart();
    Reader reader{*buffer};
    put(*buffer, "0");
    assert(reader.take() == "0");
    for (unsigned i = 1; i <= LineBuffer::slots + 5; ++i)
        put(*buffer, std::to_string(i));
    assert(reader.take() == "6" && reader.missed == 5);
    for (unsigned i = 7; i <= LineBuffer::slots + 5; ++i)
        assert(reader.take() == std::to_string(i) && !reader.missed);
    assert(reader.take().empty());
    // A cursor ahead of all lines gets nothing.
    reader.cursor = UINT32_MAX;
    assert(reader.take().empty());
}

// The task of a claim was deleted: given up after 5 s, also across the wrap of millis().
void testStuck(uint32_t start)
{
    const History buffer = std::make_unique<LineBuffer>();
    buffer->endStart();
    Reader reader{*buffer};
    const auto stuck = buffer->claim(start);
    put(*buffer, "behind", start + 1);
    // A reader waits for it, and may have the time from before the claim.
    assert(reader.take(start).empty() && reader.take(start - 1).empty() && reader.take(start + 4999).empty());
    assert(reader.take(start + 5000) == "behind" && reader.missed == 1);

    // While it is the oldest, a new line is dropped, and after 5 s it takes the slot.
    for (unsigned i = 2; i < LineBuffer::slots; ++i)
        put(*buffer, "x", start);
    assert(!buffer->claim(start + 4999).line);
    const auto again = buffer->claim(start + 5000);
    assert(again.line == stuck.line && again.number == LineBuffer::slots + 2);
    // A late publish does not touch the line that has the place now.
    buffer->publish(stuck, LineBuffer::contentOf("x", 1), errorSeverity);
    for (unsigned i = 2; i < LineBuffer::slots; ++i)
        assert(reader.take(start) == "x" && !reader.missed);
    assert(reader.take(start + 5000).empty());
    strcpy(again.line->text, "again");
    buffer->publish(again, LineBuffer::contentOf(again.line->text, 5), debugSeverity);
    assert(reader.take(start + 5000) == "again" && reader.missed == 1);
}

// Errors, warnings and information stay when debug lines push them out.
void testImportant()
{
    const History buffer = std::make_unique<LineBuffer>();
    buffer->endStart();
    put(*buffer, "error", 1, errorSeverity);
    put(*buffer, "debug", 2);
    put(*buffer, std::string(200, 'w'), 3, warningSeverity);
    put(*buffer, "info", 4, infoSeverity);
    Reader reader{*buffer};
    // Still in the history: once, and whole.
    assert(reader.take() == "error" && reader.take() == "debug" && reader.take() == std::string(200, 'w'));
    assert(reader.take() == "info" && reader.take().empty());
    for (unsigned i = 0; i < LineBuffer::slots; ++i)
        put(*buffer, "x", 5);
    Reader late{*buffer};
    assert(late.take() == "error" && !late.missed && late.line.atMs == 1 && late.line.severity == errorSeverity);
    assert(late.take() == std::string(LineBuffer::importantSize, 'w') && late.missed == 1 && late.line.atMs == 3);
    assert(late.take() == "info" && !late.missed && late.line.number == 4);
    for (unsigned i = 0; i < LineBuffer::slots; ++i)
        assert(late.take() == "x" && !late.missed);
    assert(late.take().empty());

    // The newest 8 of them.
    for (int i = 0; i < 10; ++i)
        put(*buffer, std::to_string(i), 6, errorSeverity);
    for (unsigned i = 0; i < LineBuffer::slots; ++i)
        put(*buffer, "y", 7);
    Reader last{*buffer};
    for (int i = 2; i < 10; ++i)
        assert(last.take() == std::to_string(i));
    assert(last.take() == "y");
}

void fill(LineBuffer &buffer)
{
    for (unsigned i = 0; i < LineBuffer::slots; ++i)
        put(buffer, "fill", 99);
}

// A repeat of an error, a warning or an information takes the place of its older copy.
void testRepeats()
{
    const History buffer = std::make_unique<LineBuffer>();
    buffer->endStart();
    const std::string one = "[E][a.cpp:1] f(): one", two = "[E][a.cpp:2] f(): two";
    // Only what is behind the millis counts, also when the number gets longer.
    put(*buffer, "[    10]" + one, 10, errorSeverity);
    put(*buffer, "[    11]" + two, 11, errorSeverity);
    put(*buffer, "[999999]" + one, 12, errorSeverity);
    put(*buffer, "[999999]" + two, 13, errorSeverity);
    put(*buffer, "[1000000]" + one, 14, errorSeverity);
    // The history itself has every line.
    Reader all{*buffer};
    for (unsigned times : {1, 1, 2, 2, 3})
        assert(!all.take().empty() && !all.missed && all.line.times == times);
    fill(*buffer);
    Reader late{*buffer};
    assert(late.take() == "[999999]" + two && late.missed == 3 && late.line.times == 2 && late.line.atMs == 13);
    assert(late.take() == "[1000000]" + one && !late.missed && late.line.times == 3 && late.line.atMs == 14);
    assert(late.take() == "fill" && late.line.times == 1);

    // Another severity is another line, and debug lines are never taken together.
    put(*buffer, "[    20]" + one, 20, warningSeverity);
    assert((all.cursor = buffer->newest() - 1, all.take() == "[    20]" + one && all.line.times == 1));
    put(*buffer, "[    21]twice", 21);
    put(*buffer, "[    22]twice", 22);
    assert(all.take() == "[    21]twice" && all.line.times == 1 && all.take() == "[    22]twice" && all.line.times == 1);
}

// Long lines that differ only where the important ones are cut stay apart.
void testRepeatsCut()
{
    const History buffer = std::make_unique<LineBuffer>();
    buffer->endStart();
    const std::string head = "[     1]" + std::string(150, 'a');
    put(*buffer, head + "x", 0, errorSeverity);
    put(*buffer, head + "y", 0, errorSeverity);
    put(*buffer, head + "xx", 0, errorSeverity);
    // Also longer than a slot.
    put(*buffer, "[     1]" + std::string(300, 'b'), 0, errorSeverity);
    put(*buffer, "[     1]" + std::string(301, 'b'), 0, errorSeverity);
    fill(*buffer);
    Reader late{*buffer};
    for (int i = 0; i < 5; ++i)
        assert(late.take().size() == LineBuffer::importantSize && !late.missed && late.line.times == 1);
    assert(late.take() == "fill");
}

// The slot for a new line is that of the oldest one, not the next one by position.
void testRepeatsSlot()
{
    const History buffer = std::make_unique<LineBuffer>();
    buffer->endStart();
    for (unsigned i = 0; i < LineBuffer::importantSlots; ++i)
        put(*buffer, std::to_string(i), 0, infoSeverity);
    put(*buffer, "0", 0, infoSeverity);
    put(*buffer, "new", 0, infoSeverity);
    fill(*buffer);
    Reader late{*buffer};
    for (unsigned i = 2; i < LineBuffer::importantSlots; ++i)
        assert(late.take() == std::to_string(i));
    assert(late.take() == "0" && late.line.times == 2 && late.take() == "new" && late.take() == "fill");

    // The count stays at its highest value.
    for (int i = 0; i < 70000; ++i)
        put(*buffer, "often", 0, errorSeverity);
    late.cursor = buffer->newest() - 1;
    assert(late.take() == "often" && late.line.times == UINT16_MAX);

    // The later of two repeats is published first: it keeps its place.
    const auto first = buffer->claim(0), second = buffer->claim(0);
    for (const auto &claim : {second, first})
    {
        strcpy(claim.line->text, "pair");
        buffer->publish(claim, LineBuffer::contentOf("pair", 4), errorSeverity);
    }
    fill(*buffer);
    late.cursor = first.number - 1;
    assert(late.take() == "pair" && late.line.number == second.number && late.line.times == 2);
}

// Two writers and two readers. Every line that a reader gets is whole and the numbers rise.
void testThreads()
{
    const History buffer = std::make_unique<LineBuffer>();
    std::mutex lock;
    buffer->endStart();
    constexpr int each = 4000;
    std::atomic<int> running{2};
    const auto produce = [&] {
        for (int i = 0; i < each; ++i)
        {
            lock.lock();
            const auto claim = buffer->claim(0);
            lock.unlock();
            if (!claim.line)
                continue;
            const int length = snprintf(claim.line->text, sizeof(claim.line->text), "%u %u", unsigned(claim.number),
                                        unsigned(claim.number));
            lock.lock();
            buffer->publish(claim, LineBuffer::contentOf(claim.line->text, length),
                            claim.number % 5 ? debugSeverity : errorSeverity);
            lock.unlock();
            std::this_thread::yield();
        }
        --running;
    };
    const auto consume = [&] {
        uint32_t cursor = 0, lines = 0, missed = 0;
        Line line;
        for (;;)
        {
            const bool done = !running;
            lock.lock();
            const bool found = buffer->next(cursor, 0, line);
            lock.unlock();
            if (!found)
            {
                if (done)
                    break;
                std::this_thread::yield();
                continue;
            }
            unsigned first, second;
            assert(line.number > cursor && sscanf(line.text, "%u %u", &first, &second) == 2);
            assert(first == line.number && second == line.number);
            missed += line.number - cursor - 1;
            cursor = line.number;
            ++lines;
        }
        assert(lines && lines + missed == cursor && cursor <= 2 * each);
    };
    std::thread one(produce), two(produce), reads(consume), also(consume);
    one.join();
    two.join();
    reads.join();
    also.join();
    assert(buffer->newest() == 2 * each);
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
        assert(severityOf(other) == 0);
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

    // So has a piece without a level, such as those of the report of the chip.
    serial.clear();
    __wrap_log_printf("  Model             : ");
    assert(serial == "  Model             : " && newest() == 1);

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
    // The lines of the history stay for other readers.
    Line line;
    assert(next(0, line) && line.number == 1 && line.severity == infoSeverity && next(1, line) && line.number == 2);
    assert(newest() == 3);
    // 2000 ms old, at 08:00:00.250.
    assert(got[0] == "<134>1 2027-01-15T07:59:58.250Z test-station ESP32APRS - - - [     5][I][boot.cpp:9] setup(): start 1");
    assert(got[1].rfind("<131>1 2027-01-15T07:59:58.250Z ", 0) == 0 && ends(got[1], "run(): while an edit runs"));

    // Lines above the level are passed over. The settings are read only when they have changed.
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

    // Without an uplink the newest lines stay and the socket goes. The older ones are told.
    syslogService(false);
    assert(openSockets == 0);
    for (unsigned i = 0; i < LineBuffer::slots + 5; ++i)
        logged('W', std::to_string(i).c_str());
    for (unsigned i = 0; i < 10; ++i)
        syslogService(true);
    got = received();
    assert(openSockets == 1 && lookups == 2 && got.size() == LineBuffer::slots + 1);
    assert(got[0].rfind("<132>1 ", 0) == 0 && ends(got[0], "- - - [syslog] 5 lines lost"));
    assert(ends(got[1], ": 5") && ends(got.back(), ": " + std::to_string(LineBuffer::slots + 4)));

    // An error that debug lines push out arrives all the same.
    syslogService(false);
    logged('E', "kept from the flood");
    for (unsigned i = 0; i < LineBuffer::slots + 6; ++i)
        logged('D', "flood");
    for (unsigned i = 0; i < 3; ++i)
        syslogService(true);
    got = received();
    assert(got.size() == 2 && ends(got[0], ": kept from the flood") && ends(got[1], "- - - [syslog] 6 lines lost"));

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

    // Off: what waits is dropped, and nothing waits for later.
    logged('E', "waits");
    config.en_syslog = false;
    changed();
    syslogService(true);
    assert(openSockets == 0);
    logged('E', "while off");
    syslogService(true);
    assert(serial.find("while off") != std::string::npos && received().empty());
    // The history has it for the page.
    Line off;
    assert(next(newest() - 1, off) && std::string(off.text, off.length).find("while off") != std::string::npos);
    config.en_syslog = true;
    changed();
    syslogService(true);
    assert(received().empty() && openSockets == 1);
    logged('E', "on again");
    syslogService(true);
    got = received();
    assert(got.size() == 1 && ends(got[0], ": on again"));

    // Reconnect on a new link, even if socket creation initially fails.
    // Keep pending lines and reuse this link's DNS answer during the backoff.
    syslogService(false);
    now = UINT32_MAX - 30000u;
    logged('E', "waiting for a socket");
    const int previousLookups = lookups, previousAttempts = socketAttempts;
    socketUnavailable = true;
    syslogService(true);
    assert(!openSockets && lookups == previousLookups + 1);
    now += 59999;
    syslogService(true);
    assert(socketAttempts == previousAttempts + 1 && received().empty());
    socketUnavailable = false;
    ++now;
    syslogService(true);
    got = received();
    assert(openSockets == 1 && socketAttempts == previousAttempts + 2 && lookups == previousLookups + 1);
    assert(got.size() == 1 && ends(got[0], ": waiting for a socket"));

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

// A start with syslog off ends the start phase: the newest lines stay.
void testOffAtStart()
{
    for (unsigned i = 0; i < LineBuffer::slots + 3; ++i)
        logged('D', "boot");
    Line line;
    assert(next(LineBuffer::slots - 1, line) && !next(LineBuffer::slots, line));
    syslogService(true);
    logged('D', "running");
    assert(next(LineBuffer::slots + 3, line) && line.number == LineBuffer::slots + 4);
    assert(openSockets == 0 && lookups == 0);
}

} // namespace

// A start with both off has no buffer. The settings turned on later take it at once.
void testSwitchedOnLater(bool page)
{
    const uint16_t port = listenOnLoopback();
    syslogService(true);
    logged('E', "nobody keeps this");
    assert(!heapBlocks && !newest() && openSockets == 0);
    (page ? config.syslog_log_page : config.en_syslog) = true;
    config.syslog_port = port;
    strcpy(config.syslog_server, "127.0.0.1");
    changed();
    syslogService(true);
    assert(heapBlocks == 1);
    logged('E', "from now on");
    syslogService(true);
    Line line;
    assert(next(0, line) && line.number == 1);
    const std::vector<std::string> got = received();
    assert(page ? got.empty() : got.size() == 1 && ends(got[0], ": from now on"));
    // Off again: the buffer stays until the next start.
    config.en_syslog = config.syslog_log_page = false;
    changed();
    syslogService(true);
    assert(heapBlocks == 1 && newest() == 1);
    close(server);
}

// With "off" or "late": a start of a device, which needs its own process.
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "late"))
    {
        stop(); // As setup() does with both off.
        testSwitchedOnLater(argc > 2);
        return 0;
    }
    assert(heapBlocks == 1); // Taken before main().
    if (argc > 1)
    {
        testOffAtStart();
        return 0;
    }
    testOrderAndReaders();
    testStartPhase(false);
    testStartPhase(true);
    testOverwrite();
    testStuck(1000);
    testStuck(0xfffffff0u);
    testImportant();
    testRepeats();
    testRepeatsCut();
    testRepeatsSlot();
    testThreads();
    testFormat();
    testSender();
    puts("Log history, syslog format and sender passed");
}
