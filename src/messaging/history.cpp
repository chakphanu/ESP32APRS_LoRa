#include "history.h"
#include "app/task_mutex.h"
#include <cstring>
#include <new>
#include <strings.h>

extern msgType *msgQueue;
extern uint16_t msgID;

namespace {
fw::TaskMutex historyMutex;

// The caller holds historyMutex. Match the entire station including its SSID.
// Received messages without a decimal number all have id 0: only a repeated
// text is the same message.
int findLocked(const char *call, uint16_t id, bool rx, std::string_view text = {})
{
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        const msgType &row = msgQueue[i];
        if (row.text && row.msgID == id && row.rxtx == rx && !strcasecmp(row.callsign, call) &&
            (id || !rx || text == row.text))
            return i;
    }
    return -1;
}

int oldestLocked()
{
    int oldest = 0;
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        if (!msgQueue[i].text)
            return i;
        if (msgQueue[i].time < msgQueue[oldest].time)
            oldest = i;
    }
    return oldest;
}

bool due(const msgType &row, time_t now, uint16_t interval)
{
    return row.text && !row.rxtx && row.ack > 0 && now - row.time > interval;
}
} // namespace

int pkgMsgUpdate(const char *call, std::string_view text, uint16_t id, int8_t ack, bool rx, bool encrypted)
{
    if (!call || !*call || text.empty())
        return -1;

    msgType next{};
    next.time = time(nullptr);
    next.msgID = id;
    next.ack = ack;
    next.rxtx = rx;
    next.encrypted = encrypted;
    next.length = text.size() + 1;
    memcpy(next.callsign, call, strnlen(call, sizeof(next.callsign) - 1));

    std::unique_ptr<char[]> replacement, retired;
    for (;;)
    {
        {
            std::lock_guard<fw::TaskMutex> guard(historyMutex);
            if (!msgQueue)
                return -1;
            int index = findLocked(next.callsign, id, rx, text);
            if (index < 0)
                index = oldestLocked();
            msgType &row = msgQueue[index];
            if (replacement || (row.text && row.length >= next.length))
            {
                if (replacement)
                {
                    retired.reset(row.text);
                    next.text = replacement.release();
                }
                else
                {
                    next.text = row.text;
                    memcpy(next.text, text.data(), text.size());
                    next.text[text.size()] = '\0';
                }
                row = next;
                return index;
            }
        }
        // Re-select the slot after allocating. Failure preserves all old fields.
        replacement.reset(new (std::nothrow) char[next.length]);
        if (!replacement)
            return -1;
        memcpy(replacement.get(), text.data(), text.size());
        replacement[text.size()] = '\0';
    }
}

bool snapshotMessages(MessageHistorySnapshot &out)
{
    // Size first. If another writer grew the table, retry once with fresh sizes.
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        size_t count = 0, bytes = 0;
        {
            std::lock_guard<fw::TaskMutex> guard(historyMutex);
            if (!msgQueue)
                return false;
            for (int i = 0; i < PKGLISTSIZE; ++i)
            {
                const msgType &row = msgQueue[i];
                if (row.text && row.time > 0)
                {
                    ++count;
                    bytes += row.length;
                }
            }
        }

        MessageHistorySnapshot copy;
        if (count)
        {
            copy.rows.reset(new (std::nothrow) msgType[count]);
            copy.text.reset(new (std::nothrow) char[bytes]);
            if (!copy.rows || !copy.text)
                return false;
            bool changed = false;
            {
                std::lock_guard<fw::TaskMutex> guard(historyMutex);
                for (int i = 0; i < PKGLISTSIZE; ++i)
                {
                    const msgType &row = msgQueue[i];
                    if (!row.text || row.time <= 0)
                        continue;
                    if (copy.count == count || row.length > bytes - copy.textBytes)
                    {
                        changed = true;
                        break;
                    }
                    msgType &dest = copy.rows[copy.count++];
                    dest = row;
                    dest.text = copy.text.get() + copy.textBytes;
                    memcpy(dest.text, row.text, row.length);
                    copy.textBytes += row.length;
                }
            }
            if (changed)
                continue;
        }

        // Stable chronological display without moving live retry slots.
        for (size_t i = 1; i < copy.count; ++i)
        {
            const msgType row = copy.rows[i];
            size_t j = i;
            while (j && copy.rows[j - 1].time > row.time)
            {
                copy.rows[j] = copy.rows[j - 1];
                --j;
            }
            copy.rows[j] = row;
        }
        out = std::move(copy);
        return true;
    }
    return false;
}

namespace fw::messages {
uint16_t nextId()
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    return ++msgID;
}

int acknowledge(const char *call, uint16_t id)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    if (!msgQueue || !call || !*call)
        return -1;
    int index = findLocked(call, id, false);
    if (index >= 0)
        msgQueue[index].ack = -2;
    return index;
}

int reject(const char *call, uint16_t id)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    if (!msgQueue || !call || !*call)
        return -1;
    const int index = findLocked(call, id, false);
    if (index < 0 || msgQueue[index].ack <= 0)
        return -1;
    msgQueue[index].ack = 0;
    return index;
}

bool readNextRetry(int &index, time_t now, uint16_t interval, Retry &out)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    // One lock for the entire idle scan, independent of the slot count.
    if (!msgQueue || index < 0)
        index = PKGLISTSIZE;
    while (index < PKGLISTSIZE && !due(msgQueue[index], now, interval))
        ++index;
    if (index >= PKGLISTSIZE)
        return false;
    const msgType &row = msgQueue[index];
    if (row.length > sizeof(out.text))
        return false;
    memcpy(out.text, row.text, row.length);
    memcpy(out.callsign, row.callsign, sizeof(out.callsign));
    out.id = row.msgID;
    out.remaining = row.ack;
    out.encrypted = row.encrypted;
    out.timestamp = row.time;
    return true;
}

bool claimRetry(int index, time_t now, uint16_t interval, const Retry &retry, bool sendable)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    if (!msgQueue || index < 0 || index >= PKGLISTSIZE)
        return false;
    msgType &row = msgQueue[index];
    if (!due(row, now, interval) || row.msgID != retry.id || row.ack != retry.remaining ||
        row.time != retry.timestamp || strcmp(row.callsign, retry.callsign) ||
        strcmp(row.text, retry.text))
        return false;
    // Keep the original interval and final-attempt rules.
    row.ack = sendable ? row.ack - 1 : 0;
    if (row.ack > 0)
        row.time = now + interval;
    return true;
}
} // namespace fw::messages
