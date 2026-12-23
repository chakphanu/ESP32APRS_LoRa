#ifdef LOG_FILE
#include "log_page.h"
#include "json_object.h"
#include "app/power_activity.h"
#include "login.h"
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
    if (!loggedIn(request))
        return askLogin(request);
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

void clearRamLog() { fw::storage::logStore().clear(); }

void describeRamLog(JsonObject &json)
{
    const auto stats = logStore().stats();
    json.number("log_used", stats.bytesUsed);
    json.number("log_size", stats.capacity);
    json.beginList("log");
    for (size_t i = 0; i < logKindCount; ++i)
    {
        const LogKind kind = LogKind(i);
        char oldest[20], newest[20];
        rowTime(kind, UINT32_MAX, oldest);
        rowTime(kind, 1, newest);
        json.beginItem();
        json.text("name", logName(kind));
        json.number("rows", stats.rows[i]);
        json.text("oldest", oldest);
        json.text("newest", newest);
        json.endItem();
    }
    json.endList();
}

} // namespace fw::web
#endif // LOG_FILE
