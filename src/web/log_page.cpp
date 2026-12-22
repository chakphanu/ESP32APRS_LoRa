#ifdef LOG_FILE
#include "log_page.h"
#include "app/power_activity.h"
#include "config.h"
#include "storage/log_store.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <cstring>
#include <memory>
#include <new>

namespace fw::web {
namespace {

using fw::storage::LogCursor;
using fw::storage::LogKind;
using fw::storage::logKindCount;
using fw::storage::logLineCapacity;
using fw::storage::logName;
using fw::storage::logStore;

constexpr uint32_t viewRows = 100;

// One response in progress. It holds one line, so a slow client never holds
// the store, and frees itself with the response.
struct Transfer {
    LogCursor cursor;
    size_t length = 0;
    size_t sent = 0;
    bool finished = false;
    char line[logLineCapacity];

    size_t fill(char *out, size_t capacity)
    {
        size_t used = 0;
        while (used < capacity)
        {
            if (sent == length)
            {
                sent = 0;
                length = logStore().next(cursor, line);
                if (!length && cursor.lost)
                {
                    length = snprintf(line, sizeof(line), "# %u rows were overwritten or cleared during the transfer\r\n",
                                      unsigned(cursor.lost));
                    cursor.lost = 0;
                }
                finished = !length;
                if (finished)
                    break;
            }
            const size_t left = length - sent;
            const size_t count = left < capacity - used ? left : capacity - used;
            std::memcpy(out + used, line + sent, count);
            used += count;
            sent += count;
        }
        return used;
    }
};

// Every web callback runs in the AsyncTCP task, so one transfer at a time
// needs no lock. The turn ends with the last byte handed out, because a client
// may keep the connection open after it, or with the response on a disconnect.
std::weak_ptr<Transfer> active;

size_t fillAndRelease(const std::shared_ptr<Transfer> &transfer, char *out, size_t capacity)
{
    const size_t used = transfer->fill(out, capacity);
    // The library may ask again after the end, when the turn is another's.
    if (transfer->finished && active.lock() == transfer)
        active.reset();
    return used;
}

bool parseKind(const String &name, LogKind &kind)
{
    for (size_t i = 0; i < logKindCount; ++i)
    {
        kind = LogKind(i);
        if (!std::strcmp(name.c_str(), logName(kind)))
            return true;
    }
    return false;
}

// The time column of the first of the last wanted rows, empty without a row.
void rowTime(LogKind kind, uint32_t wanted, char (&out)[20])
{
    out[0] = '\0';
    char line[logLineCapacity];
    LogCursor cursor = logStore().open(kind, wanted);
    while (logStore().next(cursor, line))
    {
        // A header starts with a letter.
        if (line[0] < '0' || line[0] > '9')
            continue;
        std::memcpy(out, line, sizeof(out) - 1);
        out[sizeof(out) - 1] = '\0';
        return;
    }
}

} // namespace

void handleRamLog(AsyncWebServerRequest *request)
{
    if (!request->authenticate(config.http_username, config.http_password))
        return request->requestAuthentication();
    fw::power::noteStandbyActivity();

    LogKind kind;
    if (!request->hasArg("kind") || !parseKind(request->arg("kind"), kind))
        return request->send(404, "text/plain", "Unknown log");
    if (!active.expired())
        return request->send(503, "text/plain", "Another log transfer is in progress, please retry");
    std::shared_ptr<Transfer> transfer(new (std::nothrow) Transfer);
    if (!transfer)
        return request->send(503, "text/plain", "Device busy, please retry");

    const bool download = request->hasArg("download");
    transfer->cursor = logStore().open(kind, download ? UINT32_MAX : viewRows);
    AsyncWebServerResponse *response = request->beginChunkedResponse(
        download ? "text/csv" : "text/plain; charset=utf-8",
        [transfer](uint8_t *out, size_t capacity, size_t) {
            return fillAndRelease(transfer, reinterpret_cast<char *>(out), capacity);
        });
    if (!response)
        return request->send(503, "text/plain", "Device busy, please retry");
    active = transfer;
    if (download)
    {
        char disposition[48];
        snprintf(disposition, sizeof(disposition), "attachment; filename=\"%s-ram.csv\"", logName(kind));
        response->addHeader("Content-Disposition", disposition);
    }
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
}

void appendRamLogTable(char *html)
{
    size_t used = std::strlen(html);
    const size_t capacity = used + ramLogTableCapacity;
    const auto append = [&](const char *format, auto... values) {
        const int length = snprintf(html + used, capacity - used, format, values...);
        if (length > 0)
            used += size_t(length) < capacity - used ? size_t(length) : capacity - used - 1;
    };
    const auto stats = logStore().stats();
    append("<br><div style=\"font-size: 8pt;text-align:left;\"><b>RAM log: </b>%u of %u KByte used. "
           "Its rows are lost on reboot, deep sleep or power loss.</div>\n"
           "<table border=\"1\"><tr align=\"center\" bgcolor=\"#03DDFC\"><th width=\"100\"><b>RAM LOG</b></th>"
           "<th><b>ROWS</b></th><th width=\"170\"><b>OLDEST</b></th><th width=\"170\"><b>NEWEST</b></th>"
           "<th width=\"50\"><b>VIEW</b></th><th width=\"100\"><b>DOWNLOAD</b></th></tr>\n",
           unsigned((stats.bytesUsed + 1023) / 1024), unsigned(stats.capacity / 1024));
    for (size_t i = 0; i < logKindCount; ++i)
    {
        const LogKind kind = LogKind(i);
        const char *name = logName(kind);
        char oldest[20], newest[20];
        rowTime(kind, UINT32_MAX, oldest);
        rowTime(kind, 1, newest);
        append("<tr><td>%s</td><td align=\"right\">%u</td><td align=\"center\">%s</td><td align=\"center\">%s</td>",
               name, unsigned(stats.rows[i]), oldest, newest);
        append("<td align=\"center\"><a href=\"/logram?kind=%s\" target=\"_blank\">VIEW</a></td>"
               "<td align=\"center\"><a href=\"/logram?kind=%s&amp;download=1\">DOWNLOAD</a></td></tr>\n",
               name, name);
    }
    append("%s", "</table>\n<form accept-charset=\"UTF-8\" action=\"#\" enctype='multipart/form-data' "
                 "id=\"formDelete\" method=\"post\"><input name=\"ramclear\" type=\"hidden\" />"
                 "<button name=\"commit\" type=\"submit\" style=\"background-color:red;color:white\">"
                 "CLEAR RAM LOG</button></form><br>\n");
}

} // namespace fw::web
#endif // LOG_FILE
