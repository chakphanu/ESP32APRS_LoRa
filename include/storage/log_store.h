#pragma once

#include "app/task_mutex.h"
#include "storage/log_ring.h"
#include <atomic>

namespace fw::storage {

struct LogStats {
    size_t capacity; // Zero until the store has memory.
    size_t bytesUsed;
    uint32_t rows[logKindCount];
    uint32_t evicted;     // Rows dropped to make room for newer ones.
    uint32_t rejected;    // Rows with an empty or too long line.
    uint32_t unallocated; // Rows dropped without memory.
};

// The newest log lines, in RAM only: nothing survives a reboot or deep sleep.
// The first row allocates the memory, PSRAM if the board has any and a small
// internal block otherwise, and it is kept until the reboot. A board that
// never logs pays only for this object.
//
// Task context only. taskAPRS is the only one to push; any task may call the
// rest. The lock is held for copies within the ring, never for an allocation.
// A push waits for at most the one line that each reader is copying: a reader
// that loops lets a waiting push go first.
class LogStore {
public:
    static constexpr size_t psramBytes = 64 * 1024;
    static constexpr size_t internalBytes = 8 * 1024;
    static constexpr uint32_t retryMs = 10 * 60 * 1000;

    enum class Result : uint8_t { Stored, Rejected, NoMemory };

    // After a failed allocation the next attempt is retryMs later.
    Result push(LogKind kind, const char *header, size_t headerLength,
                const char *row, size_t rowLength, uint32_t nowMs);
    // Count a row that the caller dropped without memory to format it.
    void countUnallocated();

    // Readers copy one whole line per call, so a slow client holds no lock.
    // open() starts at the oldest row, or at the last wanted ones.
    LogCursor open(LogKind kind, uint32_t wanted = UINT32_MAX);
    size_t next(LogCursor &cursor, char (&out)[logLineCapacity]);

    void clear();
    LogStats stats();

private:
    static constexpr unsigned skipSteps = 16; // Rows passed over per lock.

    bool prepare(uint32_t nowMs);
    void letPushGo() const;

    TaskMutex mutex;
    std::atomic<bool> pushing{false};
    LogRing ring;
    bool failed = false;
    uint32_t failedMs = 0;
    uint32_t rejected = 0;
    uint32_t unallocated = 0;
};

// The store of this firmware. taskAPRS pushes, other tasks read.
LogStore &logStore();

} // namespace fw::storage
