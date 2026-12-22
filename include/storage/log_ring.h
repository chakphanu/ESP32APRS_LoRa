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
constexpr size_t logTelemetryHeaderCapacity = 184;

constexpr size_t logHeaderLimit(LogKind kind)
{
    return kind == LogKind::Weather ? logLineCapacity : logTelemetryHeaderCapacity;
}

// Position of one reader, fixed to the rows present when it was opened.
struct LogCursor {
    LogKind kind = LogKind::Tracker;
    uint32_t lost = 0; // Rows evicted or cleared before this reader reached them.
    bool atHeader = false; // The last line read was a header.
    // Used by LogRing only.
    uint32_t row = 0;    // Number of the next row of the kind.
    uint32_t end = 0;
    uint32_t header = 0; // Number of the last header read, zero for none.
    size_t offset = 0;   // Of the next row, valid while that row lives.
};

// Drop-oldest FIFO of complete text lines, shared by all log kinds. A header
// line is stored only when it differs from the previous one of its kind. When
// it is evicted it moves to the header slot of the kind, so the rows that
// remain always have their header. Entries never move.
//
// Each row links to its header and to the next row of its kind. A read
// therefore copies one line and never searches the ring.
//
// No clock, lock or allocation. The owner serializes every call.
class LogRing {
public:
    // Header slots followed by the entries.
    static constexpr size_t headerBytes =
        (logKindCount - 1) * logTelemetryHeaderCapacity + logLineCapacity;
    static constexpr size_t minimumBytes = headerBytes + logLineCapacity + 16;
    static constexpr size_t maximumBytes = headerBytes + 4 * 65536;

    // memory is 4-byte aligned and outlives the ring. False if the size is out
    // of range.
    bool attach(void *memory, size_t bytes);
    bool attached() const { return data != nullptr; }

    // Copies both lines. False if a line is empty or too long, or without
    // memory; the ring is unchanged then.
    bool push(LogKind kind, const char *header, size_t headerLength,
              const char *row, size_t rowLength);

    LogCursor open(LogKind kind) const;
    // Copies the next whole line, terminated, and returns its length. Zero at
    // the end. A header comes first and again wherever the columns change.
    size_t next(LogCursor &cursor, char (&out)[logLineCapacity]) const;
    // Passes over rows until only the last wanted ones are left, at most steps
    // of them. False if there is more to pass over.
    bool skip(LogCursor &cursor, uint32_t wanted, unsigned steps) const;

    // Drops every line and header. An open reader ends.
    void clear();

    size_t capacity() const { return size; }
    size_t bytesUsed() const { return used; }
    uint32_t rows(LogKind kind) const { return slots[size_t(kind)].rows; }
    uint32_t evictedRows() const { return evicted; }

private:
    enum class Type : uint8_t { Row, Header, Pad };
    struct Entry {
        uint16_t length; // Text length, without padding.
        LogKind kind;
        Type type;
        uint32_t header; // Number of this header, or of the header of this row.
        // Offsets in units of four bytes, rows only.
        uint16_t headerAt;
        uint16_t nextAt; // Next row of the kind, set when that row is pushed.
    };
    struct Slot {
        uint32_t rows;    // Rows in the ring.
        uint32_t pushed;  // Rows pushed since boot; the number of the next row.
        size_t firstAt;   // Offset of the oldest row.
        size_t lastAt;    // Offset of the newest row.
        uint32_t headers; // Number of the last header pushed, counted from one.
        size_t headerAt;  // Its offset while it is in the ring.
        uint32_t saved;   // Number of the last header evicted. Its text is in the slot.
        uint16_t savedLength;
        bool cleared;     // The next row must bring its header again.
    };

    static size_t entrySize(size_t length) { return (sizeof(Entry) + length + 3) & ~size_t{3}; }
    char *slotText(LogKind kind) const { return headers + size_t(kind) * logTelemetryHeaderCapacity; }
    Entry load(size_t offset) const;
    void store(size_t offset, const Entry &entry);
    size_t headerText(LogKind kind, uint32_t number, size_t offset, const char *&text) const;
    bool sameHeader(LogKind kind, const char *header, size_t length) const;
    bool seek(LogCursor &cursor) const;
    static void advance(LogCursor &cursor, const Entry &row);
    void evictOldest();
    size_t append(const Entry &entry, const char *text);

    char *headers = nullptr;
    char *data = nullptr;
    size_t size = 0;
    size_t head = 0; // Next write.
    size_t tail = 0; // Oldest entry, or the pad in front of it.
    size_t used = 0; // Entries and pads.
    uint32_t evicted = 0;
    Slot slots[logKindCount] = {};
};

} // namespace fw::storage
