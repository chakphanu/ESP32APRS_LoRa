#pragma once

#include "app/task_mutex.h"
#include "storage/log_ring.h"

namespace fw::storage {

struct LogStats {
    size_t capacity; // Zero until the store has memory.
    size_t bytesUsed;
    uint32_t rows[logKindCount];
    uint32_t evicted;     // Rows dropped to make room for newer ones.
    uint32_t rejected;    // Rows with an empty or too long line.
    uint32_t unallocated; // Rows dropped without memory.
    uint32_t gaps;        // Readers overtaken by eviction or a clear.
};

// The newest log lines, in RAM only: nothing survives a reboot or deep sleep.
// The first row allocates the memory, PSRAM if the board has any and a small
// internal block otherwise, and it is kept until the reboot. A board that
// never logs pays only for this object.
//
// Task context only. Any task may call any function; the lock is held for
// copies within the ring, never for an allocation.
class LogStore {
public:
    static constexpr size_t psramBytes = 64 * 1024;
    static constexpr size_t internalBytes = 8 * 1024;
    static constexpr uint32_t retryMs = 10 * 60 * 1000;

    enum class Result : uint8_t { Stored, Rejected, NoMemory };

    // Allocate now, for a boot with logging enabled. push() does it otherwise.
    // After a failure the next attempt is retryMs later.
    bool prepare(uint32_t nowMs);

    Result push(LogKind kind, const char *header, size_t headerLength,
                const char *row, size_t rowLength, uint32_t nowMs);

    // Readers copy one whole line per call, so a slow client holds no lock.
    LogCursor open(LogKind kind);
    size_t next(LogCursor &cursor, char (&out)[logLineCapacity]);

    void clear();
    LogStats stats();

private:
    TaskMutex mutex;
    LogRing ring;
    bool failed = false;
    uint32_t failedMs = 0;
    uint32_t rejected = 0;
    uint32_t unallocated = 0;
    uint32_t gaps = 0;
};

} // namespace fw::storage
