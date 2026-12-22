#ifdef LOG_FILE
#include "commands/log_commands.h"
#include "storage/log_store.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace fw::at {
namespace {

using namespace fw::storage;

constexpr char readPrefix[] = "AT+LOGREAD=";
constexpr long maxRows = 20;

String statistics()
{
    const LogStats stats = logStore().stats();
    char out[200];
    snprintf(out, sizeof(out),
             "SIZE:%u,USED:%u,TRK:%u,IGATE:%u,DIGI:%u,WX:%u,EVICTED:%u,REJECTED:%u,NOMEM:%u",
             unsigned(stats.capacity), unsigned(stats.bytesUsed), unsigned(stats.rows[0]),
             unsigned(stats.rows[1]), unsigned(stats.rows[2]), unsigned(stats.rows[3]),
             unsigned(stats.evicted), unsigned(stats.rejected), unsigned(stats.unallocated));
    return out;
}

// Fill out with the first line and the newest rows, all or nothing.
bool collect(LogKind kind, uint32_t rows, uint32_t found, bool headers, size_t limit, String &out)
{
    char line[logLineCapacity];
    snprintf(line, sizeof(line), "ROWS:%u/%u%s\r\n", unsigned(rows), unsigned(found),
             headers ? "" : ",NOHEADER");
    out = line;
    uint32_t sent = 0;
    LogCursor cursor = logStore().open(kind, rows);
    while (const size_t length = logStore().next(cursor, line))
    {
        if (cursor.atHeader && !headers)
            continue;
        if (out.length() + length > limit || !out.concat(line, length))
            return false;
        sent += !cursor.atHeader;
    }
    return sent == rows; // Fewer if a push took some in the meantime.
}

String readRows(LogKind kind, uint32_t rows, size_t limit)
{
    if (limit < strlen("ROWS:0/20"))
        return "ERR";
    const uint32_t stored = logStore().stats().rows[size_t(kind)];
    const uint32_t found = rows < stored ? rows : stored;
    if (!found)
        return "EMPTY";
    // The caller ends the reply with its own line end, so the last one goes.
    limit += 2;
    String out;
    if (!out.reserve(limit))
        return "ERR";
    for (const bool headers : {true, false})
        for (uint32_t count = found; count; --count)
            if (collect(kind, count, found, headers, limit, out))
            {
                out.remove(out.length() - 2);
                return out;
            }
    return "ROWS:0/" + String(unsigned(found));
}

} // namespace

std::optional<String> logCommand(const String &cmd, size_t replyLimit)
{
    if (cmd == "AT+LOGSTAT?")
        return statistics();
    if (!cmd.startsWith(readPrefix))
        return std::nullopt;
    const char *name = cmd.c_str() + sizeof(readPrefix) - 1;
    const char *comma = std::strchr(name, ',');
    if (!comma)
        return String("ERR");
    char *end;
    const long rows = std::strtol(comma + 1, &end, 10);
    if (end == comma + 1 || *end || rows < 1)
        return String("ERR");
    for (size_t i = 0; i < logKindCount; ++i)
    {
        const char *known = logName(LogKind(i));
        if (std::strlen(known) == size_t(comma - name) && !std::strncmp(name, known, comma - name))
            return readRows(LogKind(i), rows < maxRows ? rows : maxRows, replyLimit);
    }
    return String("ERR");
}

} // namespace fw::at
#endif // LOG_FILE
