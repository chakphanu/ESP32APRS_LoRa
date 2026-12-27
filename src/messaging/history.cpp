#include "history.h"
#include "app/task_mutex.h"
#include <atomic>
#include <cstring>
#include <new>
#include <strings.h>

extern msgType *msgQueue;
extern uint16_t msgID;

namespace {
fw::TaskMutex historyMutex;
std::atomic<uint32_t> version{0};

// The caller holds historyMutex. Match the entire station including its SSID.
int findSentLocked(const char *call, uint16_t id)
{
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        const msgType &row = msgQueue[i];
        if (row.text && !row.rxtx && row.msgID == id && !strcasecmp(row.callsign, call))
            return i;
    }
    return -1;
}

// A sender repeats a message with the same number and text (APRS101 page 71).
// Another text is another message: the sender has started again with its numbers.
int findReceivedLocked(const msgType &next, std::string_view text)
{
    using fw::messages::messageNumber;
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        const msgType &row = msgQueue[i];
        if (row.text && row.rxtx && messageNumber(row.number) == messageNumber(next.number) &&
            !strcasecmp(row.callsign, next.callsign) && text == row.text)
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

void setInitialAck(msgType &row, int8_t ack)
{
    row.ack = ack;
    row.retryBudget = ack > 0 ? ack : 0;
}

bool due(const msgType &row, time_t now, uint16_t interval)
{
    return row.text && !row.rxtx && row.ack > 0 && now - row.time >= interval;
}

bool visible(const msgType &row)
{
    return row.text && row.time > 0 && row.ack != fw::messages::awaitingQueue;
}

// Takes the row of the same message, or else the oldest one.
int store(const char *call, msgType next, std::string_view text)
{
    if (!call || !*call || text.empty())
        return -1;
    next.time = time(nullptr);
    next.length = text.size() + 1;
    memcpy(next.callsign, call, strnlen(call, sizeof(next.callsign) - 1));

    std::unique_ptr<char[]> replacement, retired;
    for (;;)
    {
        {
            std::lock_guard<fw::TaskMutex> guard(historyMutex);
            if (!msgQueue)
                return -1;
            int index = next.rxtx ? findReceivedLocked(next, text) : findSentLocked(next.callsign, next.msgID);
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
                ++version;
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
} // namespace

int pkgMsgUpdate(const char *call, std::string_view text, uint16_t id, int8_t ack, bool encrypted)
{
    msgType next{};
    next.msgID = id;
    setInitialAck(next, ack);
    next.encrypted = encrypted;
    return store(call, next, text);
}

uint32_t messageHistoryVersion() { return version; }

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
                if (visible(row))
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
                    if (!visible(row))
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
Delivery deliveryOf(const msgType &row)
{
    if (row.ack > 0)
        return Delivery::Waiting;
    if (row.ack == receivedAck)
        return Delivery::Received;
    return row.ack == sentAck ? Delivery::Sent : Delivery::Failed;
}

uint16_t nextId()
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    return ++msgID;
}

void finishEnqueue(int index, uint16_t id, bool queued, int8_t retries)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    if (!msgQueue || index < 0 || index >= PKGLISTSIZE)
        return;
    msgType &row = msgQueue[index];
    // An immediate ACK, rejection or replacement takes precedence.
    if (!row.text || row.rxtx || row.msgID != id || row.ack != awaitingQueue)
        return;
    setInitialAck(row, !queued ? failedAck : retries ? retries : sentAck);
    ++version;
}

int storeReceived(const char *call, const Incoming &message, std::string_view text)
{
    msgType next{};
    next.msgID = message.id();
    message.number.copy(next.number, sizeof(next.number) - 1);
    next.ack = receivedAck;
    next.rxtx = true;
    return store(call, next, text);
}

int acknowledge(const char *call, uint16_t id)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    if (!msgQueue || !call || !*call)
        return -1;
    int index = findSentLocked(call, id);
    if (index < 0)
        return -1;
    msgQueue[index].ack = sentAck;
    ++version;
    return index;
}

int reject(const char *call, uint16_t id)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    if (!msgQueue || !call || !*call)
        return -1;
    const int index = findSentLocked(call, id);
    if (index < 0 || (msgQueue[index].ack <= 0 && msgQueue[index].ack != awaitingQueue))
        return -1;
    msgQueue[index].ack = failedAck;
    ++version;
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

// Caller holds historyMutex. A slot can be replaced or answered while the
// retry is being formatted or while the TX queue takes its own copy.
static msgType *findRetryLocked(int index, const Retry &retry)
{
    if (!msgQueue || index < 0 || index >= PKGLISTSIZE)
        return nullptr;
    auto &row = msgQueue[index];
    if (!row.text || row.rxtx || row.msgID != retry.id || row.ack != retry.remaining ||
        row.time != retry.timestamp || row.encrypted != retry.encrypted ||
        strcmp(row.callsign, retry.callsign) || strcmp(row.text, retry.text))
        return nullptr;
    return &row;
}

bool retryIsCurrent(int index, time_t now, uint16_t interval, const Retry &retry)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    const auto *row = findRetryLocked(index, retry);
    return row && due(*row, now, interval);
}

void finishRetry(int index, time_t now, const Retry &retry, RetryResult result)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    auto *row = findRetryLocked(index, retry);
    if (!row)
        return;
    if (result == RetryResult::Unsendable)
        row->ack = failedAck;
    else
    {
        if (result == RetryResult::Consumed)
            --row->ack;
        // A full queue defers the retry for the same interval without
        // spending it or probing the queue on every scheduler pass.
        row->time = now;
    }
    ++version;
}
} // namespace fw::messages
