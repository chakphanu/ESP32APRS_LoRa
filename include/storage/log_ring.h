#pragma once

#include <cstddef>
#include <cstdint>

namespace fw::storage {

enum class LogKind : uint8_t { Tracker, IGate, Digi, Weather };
constexpr size_t logKindCount = 4;

// Name of a kind in file names, web requests and AT commands.
constexpr const char *logName(LogKind kind)
{
    constexpr const char *names[logKindCount] = {"trk", "igate", "digi", "wx"};
    return names[size_t(kind)];
}

// Every size below includes a terminator.
constexpr size_t logLineCapacity = 640;
constexpr size_t logTelemetryHeaderCapacity = 168;

constexpr size_t logHeaderLimit(LogKind kind)
{
    return kind == LogKind::Weather ? logLineCapacity : logTelemetryHeaderCapacity;
}

// Position of one reader, fixed to the lines present when it was opened.
// Only LogRing uses the members, except gap.
struct LogCursor {
    LogKind kind;
    bool gap = false; // Lines of any kind were evicted before this reader reached them.
    bool hasHeader = false;
    uint32_t header = 0; // Sequence of the last header read.
    uint32_t next = 0;
    uint32_t end = 0;
    size_t offset = 0; // Of the entry next, valid while that entry lives.
};

// Drop-oldest FIFO of complete text lines, shared by all log kinds. A header
// line is stored only when it differs from the previous one of its kind. When
// it is evicted it moves to the header slot of the kind, so the rows that
// remain always have their header. Entries never move.
//
// No clock, lock or allocation. The owner serializes every call.
class LogRing {
public:
    // Header slots followed by the entries.
    static constexpr size_t headerBytes =
        (logKindCount - 1) * logTelemetryHeaderCapacity + logLineCapacity;
    static constexpr size_t minimumBytes = headerBytes + logLineCapacity + 16;

    // memory is 4-byte aligned and outlives the ring. False if it is too small.
    bool attach(void *memory, size_t bytes, uint32_t firstSequence = 0);
    bool attached() const { return data != nullptr; }

    // Copies both lines. False if a line is empty or too long, or without
    // memory; the ring is unchanged then.
    bool push(LogKind kind, const char *header, size_t headerLength,
              const char *row, size_t rowLength);

    LogCursor open(LogKind kind) const;
    // Copies the next whole line, terminated, and returns its length. Zero at
    // the end. A header comes first and again wherever the columns change.
    size_t next(LogCursor &cursor, char (&out)[logLineCapacity]) const;

    // Drops every line and header. An open reader ends with a gap.
    void clear();

    size_t capacity() const { return size; }
    size_t bytesUsed() const { return used; }
    uint32_t rows(LogKind kind) const { return slots[size_t(kind)].rows; }
    uint32_t evictedRows() const { return evicted; }

private:
    enum class Type : uint8_t { Row, Header, Pad };
    struct Entry {
        uint32_t sequence;
        uint16_t length; // Text length, without padding.
        LogKind kind;
        Type type;
    };
    struct Slot {
        uint32_t rows;
        // The last header line pushed. It is in the entry at latestOffset
        // until that entry is evicted, then in the slot.
        bool hasLatest;
        uint32_t latest;
        size_t latestOffset;
        // The last header line evicted.
        uint16_t length;
        uint32_t sequence;
    };

    static size_t entrySize(size_t length) { return (sizeof(Entry) + length + 3) & ~size_t{3}; }
    static bool before(uint32_t a, uint32_t b) { return int32_t(a - b) < 0; }
    char *slotText(LogKind kind) const { return headers + size_t(kind) * logTelemetryHeaderCapacity; }
    Entry load(size_t offset) const;
    size_t locate(size_t offset) const;
    size_t after(size_t offset, const Entry &entry) const;
    bool sameHeader(LogKind kind, const char *header, size_t length) const;
    void evictOldest();
    size_t append(LogKind kind, Type type, const char *text, size_t length);

    char *headers = nullptr;
    char *data = nullptr;
    size_t size = 0;
    size_t head = 0; // Next write.
    size_t tail = 0; // Oldest entry, or the pad in front of it.
    size_t used = 0; // Entries and pads.
    uint32_t oldest = 0;
    uint32_t nextSequence = 0;
    uint32_t evicted = 0;
    Slot slots[logKindCount] = {};
};

} // namespace fw::storage
