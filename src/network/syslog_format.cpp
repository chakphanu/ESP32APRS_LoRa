#include "syslog_format.h"

#include <cstdio>
#include <ctime>

namespace fw::syslog {
namespace {

constexpr int facility = 16; // local0

// snprintf() tells the length that it wanted.
size_t written(int length, size_t capacity)
{
    if (length < 0)
        return 0;
    return static_cast<size_t>(length) < capacity ? length : capacity - 1;
}

bool printable(char c) { return c > ' ' && c < 0x7f; }

} // namespace

uint8_t severityOf(const char *line)
{
    for (unsigned i = 0; i < 32 && line[i]; ++i)
    {
        if (line[i] != ']' || line[i + 1] != '[' || !line[i + 2] || line[i + 3] != ']')
            continue;
        switch (line[i + 2])
        {
        case 'E': return errorSeverity;
        case 'W': return warningSeverity;
        case 'I': return infoSeverity;
        case 'D':
        case 'V': return debugSeverity;
        }
    }
    return infoSeverity;
}

uint8_t limitOf(uint8_t level)
{
    constexpr uint8_t limits[] = {errorSeverity, warningSeverity, infoSeverity, debugSeverity};
    return limits[level < sizeof(limits) ? level : sizeof(limits) - 1];
}

size_t formatMessage(char *out, size_t capacity, uint8_t severity, int64_t unixMs, const char *host, const char *text,
                     size_t length)
{
    while (length && (text[length - 1] == '\r' || text[length - 1] == '\n'))
        --length;
    if (!length || !capacity)
        return 0;

    char stamp[32] = "-";
    if (unixMs >= 0)
    {
        const time_t seconds = unixMs / 1000;
        tm utc{};
        gmtime_r(&seconds, &utc);
        const size_t date = strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &utc);
        snprintf(stamp + date, sizeof(stamp) - date, ".%03uZ", static_cast<unsigned>(unixMs % 1000));
    }

    char name[64];
    size_t named = 0;
    for (; host[named] && named + 1 < sizeof(name); ++named)
        name[named] = printable(host[named]) ? host[named] : '-';
    name[named] = '\0';

    size_t size = written(snprintf(out, capacity, "<%d>1 %s %s ESP32APRS - - - ", facility * 8 + severity, stamp,
                                   named ? name : "ESP32APRS"),
                          capacity);
    for (size_t i = 0; i < length && size + 1 < capacity; ++i)
    {
        const unsigned char c = text[i];
        out[size++] = c < ' ' || c == 0x7f ? ' ' : c;
    }
    out[size] = '\0';
    return size;
}

} // namespace fw::syslog
