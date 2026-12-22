#ifdef LOG_FILE
#include "storage/log_ring.h"
#include <cstring>

namespace fw::storage {

bool LogRing::attach(void *memory, size_t bytes)
{
    static_assert(minimumBytes >= headerBytes + ((sizeof(Entry) + logLineCapacity + 3) & ~size_t{3}),
                  "One line of any length must fit an empty ring");
    static_assert(headerBytes % alignof(Entry) == 0, "Entries must be aligned");
    if (!memory || bytes < minimumBytes || bytes > maximumBytes)
        return false;
    headers = static_cast<char *>(memory);
    data = headers + headerBytes;
    size = (bytes - headerBytes) & ~size_t{3};
    evicted = 0;
    clear();
    return true;
}

LogRing::Entry LogRing::load(size_t offset) const
{
    Entry entry;
    std::memcpy(&entry, data + offset, sizeof(entry));
    return entry;
}

void LogRing::store(size_t offset, const Entry &entry)
{
    std::memcpy(data + offset, &entry, sizeof(entry));
}

// The text of a header that a live row or the slot still refers to. offset is
// its place in the ring, used only if it was not evicted.
size_t LogRing::headerText(LogKind kind, uint32_t number, size_t offset, const char *&text) const
{
    const Slot &slot = slots[size_t(kind)];
    if (number == slot.saved)
    {
        text = slotText(kind);
        return slot.savedLength;
    }
    text = data + offset + sizeof(Entry);
    return load(offset).length;
}

bool LogRing::sameHeader(LogKind kind, const char *header, size_t length) const
{
    const Slot &slot = slots[size_t(kind)];
    if (slot.cleared)
        return false;
    const char *text;
    return headerText(kind, slot.headers, slot.headerAt, text) == length &&
        !std::memcmp(text, header, length);
}

void LogRing::evictOldest()
{
    // The writer wrapped here. A remainder too short for an entry has no mark.
    if (size - tail < sizeof(Entry) || load(tail).type == Type::Pad)
    {
        used -= size - tail;
        tail = 0;
    }
    const Entry entry = load(tail);
    Slot &slot = slots[size_t(entry.kind)];
    if (entry.type == Type::Header)
    {
        std::memcpy(slotText(entry.kind), data + tail + sizeof(Entry), entry.length);
        slot.savedLength = entry.length;
        slot.saved = entry.header;
    }
    else
    {
        --slot.rows;
        ++evicted;
        slot.firstAt = entry.nextAt * size_t{4};
    }
    used -= entrySize(entry.length);
    tail += entrySize(entry.length);
}

// The caller checked that the text fits an empty ring.
size_t LogRing::append(const Entry &entry, const char *text)
{
    const size_t need = entrySize(entry.length);
    size_t pad;
    for (;;)
    {
        if (!used)
            head = tail = 0;
        pad = need > size - head ? size - head : 0;
        if (used + pad + need <= size)
            break;
        evictOldest();
    }
    if (pad)
    {
        if (pad >= sizeof(Entry))
            store(head, {0, entry.kind, Type::Pad, 0, 0, 0});
        head = 0;
    }
    const size_t offset = head;
    store(offset, entry);
    std::memcpy(data + offset + sizeof(Entry), text, entry.length);
    head += need;
    if (head == size)
        head = 0;
    used += pad + need;
    return offset;
}

bool LogRing::push(LogKind kind, const char *header, size_t headerLength,
                   const char *row, size_t rowLength)
{
    if (!attached() || !headerLength || headerLength >= logHeaderLimit(kind) ||
        !rowLength || rowLength >= logLineCapacity)
        return false;
    Slot &slot = slots[size_t(kind)];
    if (!sameHeader(kind, header, headerLength))
    {
        const uint32_t number = slot.headers + 1;
        slot.headerAt = append({uint16_t(headerLength), kind, Type::Header, number, 0, 0}, header);
        slot.headers = number;
        slot.cleared = false;
    }
    const size_t offset = append({uint16_t(rowLength), kind, Type::Row, slot.headers,
                                  uint16_t(slot.headerAt / 4), 0}, row);
    if (slot.rows)
    {
        Entry last = load(slot.lastAt);
        last.nextAt = uint16_t(offset / 4);
        store(slot.lastAt, last);
    }
    else
        slot.firstAt = offset;
    slot.lastAt = offset;
    ++slot.rows;
    ++slot.pushed;
    return true;
}

LogCursor LogRing::open(LogKind kind) const
{
    const Slot &slot = slots[size_t(kind)];
    LogCursor cursor;
    cursor.kind = kind;
    cursor.row = slot.pushed - slot.rows;
    cursor.end = slot.pushed;
    cursor.offset = slot.firstAt;
    return cursor;
}

// Move a reader that eviction overtook to the oldest row. False at the end.
bool LogRing::seek(LogCursor &cursor) const
{
    const Slot &slot = slots[size_t(cursor.kind)];
    const uint32_t oldest = slot.pushed - slot.rows;
    if (cursor.row < oldest && cursor.row < cursor.end)
    {
        cursor.lost += (oldest < cursor.end ? oldest : cursor.end) - cursor.row;
        cursor.row = oldest;
        cursor.offset = slot.firstAt;
    }
    return cursor.row < cursor.end;
}

void LogRing::advance(LogCursor &cursor, const Entry &row)
{
    ++cursor.row;
    cursor.offset = row.nextAt * size_t{4};
}

size_t LogRing::next(LogCursor &cursor, char (&out)[logLineCapacity]) const
{
    out[0] = '\0';
    if (!seek(cursor))
        return 0;
    const Entry row = load(cursor.offset);
    const char *text = data + cursor.offset + sizeof(Entry);
    size_t length = row.length;
    cursor.atHeader = row.header != cursor.header;
    if (cursor.atHeader)
    {
        length = headerText(cursor.kind, row.header, row.headerAt * size_t{4}, text);
        cursor.header = row.header;
    }
    else
        advance(cursor, row);
    std::memcpy(out, text, length);
    out[length] = '\0';
    return length;
}

bool LogRing::skip(LogCursor &cursor, uint32_t wanted, unsigned steps) const
{
    while (seek(cursor) && cursor.end - cursor.row > wanted)
    {
        if (!steps--)
            return false;
        advance(cursor, load(cursor.offset));
    }
    return true;
}

void LogRing::clear()
{
    head = tail = used = 0;
    for (Slot &slot : slots)
    {
        // The numbers go on, so an open reader sees that its rows are gone.
        slot.rows = 0;
        slot.cleared = true;
    }
}

} // namespace fw::storage
#endif // LOG_FILE
