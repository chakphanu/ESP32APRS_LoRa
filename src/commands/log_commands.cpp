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
constexpr size_t maxReply = 2048;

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

// The newest rows that fit the reply, below their header.
String readRows(LogKind kind, uint32_t rows)
{
    char line[logLineCapacity];
    for (; rows; --rows)
    {
        size_t total = 0;
        LogCursor cursor = logStore().open(kind, rows);
        while (const size_t length = logStore().next(cursor, line))
            total += length;
        if (total <= maxReply)
            break;
    }
    String out;
    if (!rows || !out.reserve(maxReply))
        return "ERR";
    LogCursor cursor = logStore().open(kind, rows);
    // A row pushed since the measurement may be longer.
    while (const size_t length = logStore().next(cursor, line))
        if (out.length() + length > maxReply || !out.concat(line, length))
            break;
    out.trim(); // The caller ends the reply with its own line end.
    return out.length() ? out : String("EMPTY");
}

} // namespace

bool isLogRead(const String &cmd) { return cmd.startsWith(readPrefix); }

std::optional<String> logCommand(const String &cmd)
{
    if (cmd == "AT+LOGSTAT?")
        return statistics();
    if (!isLogRead(cmd))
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
            return readRows(LogKind(i), rows < maxRows ? rows : maxRows);
    }
    return String("ERR");
}

} // namespace fw::at
#endif // LOG_FILE
