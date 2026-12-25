#include "storage/log_store.h"
#include "app/memory_ledger.h"
#include <esp_heap_caps.h>
#include <freertos/task.h>
#include <mutex>

namespace fw::storage {
namespace {
LogStore store;
}

LogStore &logStore() { return store; }

// Without this a reader could take the lock again before the push that waits
// for it runs on the other core.
void LogStore::letPushGo() const
{
    while (pushing)
        vTaskDelay(1);
}

bool LogStore::prepare(uint32_t nowMs)
{
    {
        const std::lock_guard<TaskMutex> lock(mutex);
        if (ring.attached())
            return true;
        if (failed && nowMs - failedMs < retryMs)
            return false;
    }
    // The fallback names internal RAM: a plain malloc of this size may try
    // the PSRAM again.
    size_t bytes = LogRing::headerBytes + psramBytes;
    void *memory = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!memory)
    {
        bytes = LogRing::headerBytes + internalBytes;
        memory = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    bool ready;
    {
        const std::lock_guard<TaskMutex> lock(mutex);
        // Another task may have been first.
        ready = ring.attached();
        if (!ready && ring.attach(memory, bytes))
        {
            fw::memory::noteBlock("Log rows (tracker, IGate, weather)", memory, bytes);
            return true;
        }
        failed = !ready;
        failedMs = nowMs;
    }
    heap_caps_free(memory);
    return ready;
}

LogStore::Result LogStore::push(LogKind kind, const char *header, size_t headerLength,
                                const char *row, size_t rowLength, uint32_t nowMs)
{
    pushing = true; // prepare() takes the lock too.
    const bool ready = prepare(nowMs);
    const std::lock_guard<TaskMutex> lock(mutex);
    pushing = false;
    if (!ready)
    {
        ++unallocated;
        return Result::NoMemory;
    }
    if (!ring.push(kind, header, headerLength, row, rowLength))
    {
        ++rejected;
        return Result::Rejected;
    }
    return Result::Stored;
}

void LogStore::countUnallocated()
{
    const std::lock_guard<TaskMutex> lock(mutex);
    ++unallocated;
}

LogCursor LogStore::open(LogKind kind, uint32_t wanted)
{
    LogCursor cursor;
    {
        const std::lock_guard<TaskMutex> lock(mutex);
        cursor = ring.open(kind);
    }
    for (bool ready = false; !ready;)
    {
        letPushGo();
        const std::lock_guard<TaskMutex> lock(mutex);
        ready = ring.skip(cursor, wanted, skipSteps);
    }
    cursor.lost = 0; // The reader has not started.
    return cursor;
}

size_t LogStore::next(LogCursor &cursor, char (&out)[logLineCapacity])
{
    letPushGo();
    const std::lock_guard<TaskMutex> lock(mutex);
    return ring.next(cursor, out);
}

void LogStore::clear()
{
    const std::lock_guard<TaskMutex> lock(mutex);
    ring.clear();
}

LogStats LogStore::stats()
{
    const std::lock_guard<TaskMutex> lock(mutex);
    LogStats out{};
    out.capacity = ring.capacity();
    out.bytesUsed = ring.bytesUsed();
    for (size_t kind = 0; kind < logKindCount; ++kind)
        out.rows[kind] = ring.rows(LogKind(kind));
    out.evicted = ring.evictedRows();
    out.rejected = rejected;
    out.unallocated = unallocated;
    return out;
}

} // namespace fw::storage
