#ifdef LOG_FILE
#include "storage/log_ring.h"
#include <cstring>

namespace fw::storage {

bool LogRing::attach(void *memory, size_t bytes, uint32_t firstSequence)
{
    static_assert(minimumBytes >= headerBytes + ((sizeof(Entry) + logLineCapacity + 3) & ~size_t{3}),
                  "One line of any length must fit an empty ring");
    static_assert(headerBytes % alignof(Entry) == 0, "Entries must be aligned");
    if (!memory || bytes < minimumBytes)
        return false;
    headers = static_cast<char *>(memory);
    data = headers + headerBytes;
    size = (bytes - headerBytes) & ~size_t{3};
    nextSequence = firstSequence;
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

// The offset of a live entry that was written after the one ending at offset:
// the same offset, or the start when the writer wrapped there.
size_t LogRing::locate(size_t offset) const
{
    return size - offset < sizeof(Entry) || load(offset).type == Type::Pad ? 0 : offset;
}

size_t LogRing::after(size_t offset, const Entry &entry) const
{
    return offset + entrySize(entry.length);
}

bool LogRing::sameHeader(LogKind kind, const char *header, size_t length) const
{
    const Slot &slot = slots[size_t(kind)];
    if (!slot.hasLatest)
        return false;
    if (before(slot.latest, oldest))
        return slot.length == length && !std::memcmp(slotText(kind), header, length);
    return load(slot.latestOffset).length == length &&
        !std::memcmp(data + slot.latestOffset + sizeof(Entry), header, length);
}

void LogRing::evictOldest()
{
    const size_t offset = locate(tail);
    if (offset != tail)
        used -= size - tail;
    const Entry entry = load(offset);
    Slot &slot = slots[size_t(entry.kind)];
    if (entry.type == Type::Header)
    {
        std::memcpy(slotText(entry.kind), data + offset + sizeof(Entry), entry.length);
        slot.length = entry.length;
        slot.sequence = entry.sequence;
    }
    else
    {
        --slot.rows;
        ++evicted;
    }
    used -= entrySize(entry.length);
    tail = after(offset, entry);
    ++oldest;
}

// The caller checked that the text fits an empty ring.
size_t LogRing::append(LogKind kind, Type type, const char *text, size_t length)
{
    const size_t need = entrySize(length);
    size_t pad = 0;
    for (;;)
    {
        if (oldest == nextSequence)
            head = tail = used = 0;
        pad = need > size - head ? size - head : 0;
        if (used + pad + need <= size)
            break;
        evictOldest();
    }
    if (pad)
    {
        // A shorter remainder is skipped without a mark; see locate().
        if (pad >= sizeof(Entry))
        {
            const Entry mark{0, 0, kind, Type::Pad};
            std::memcpy(data + head, &mark, sizeof(mark));
        }
        head = 0;
    }
    const size_t offset = head;
    const Entry entry{nextSequence++, uint16_t(length), kind, type};
    std::memcpy(data + offset, &entry, sizeof(entry));
    std::memcpy(data + offset + sizeof(entry), text, length);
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
        slot.latestOffset = append(kind, Type::Header, header, headerLength);
        slot.latest = nextSequence - 1;
        slot.hasLatest = true;
    }
    append(kind, Type::Row, row, rowLength);
    ++slot.rows;
    return true;
}

LogCursor LogRing::open(LogKind kind) const
{
    LogCursor cursor{kind};
    cursor.next = oldest;
    cursor.end = nextSequence;
    cursor.offset = tail;
    return cursor;
}

size_t LogRing::next(LogCursor &cursor, char (&out)[logLineCapacity]) const
{
    out[0] = '\0';
    if (!attached())
        return 0;
    if (before(cursor.next, oldest) && before(cursor.next, cursor.end))
    {
        cursor.gap = true;
        cursor.next = oldest;
        cursor.offset = tail;
    }
    const Slot &slot = slots[size_t(cursor.kind)];
    while (before(cursor.next, cursor.end))
    {
        const size_t offset = locate(cursor.offset);
        const Entry entry = load(offset);
        // A row whose header left the ring takes it from the slot.
        const bool fromSlot = entry.kind == cursor.kind && entry.type == Type::Row && slot.length &&
            (!cursor.hasHeader || before(cursor.header, slot.sequence));
        if (!fromSlot)
        {
            cursor.offset = after(offset, entry);
            ++cursor.next;
            if (entry.kind != cursor.kind)
                continue;
        }
        if (fromSlot || entry.type == Type::Header)
        {
            cursor.header = fromSlot ? slot.sequence : entry.sequence;
            cursor.hasHeader = true;
        }
        const char *text = fromSlot ? slotText(cursor.kind) : data + offset + sizeof(Entry);
        const size_t length = fromSlot ? slot.length : entry.length;
        std::memcpy(out, text, length);
        out[length] = '\0';
        return length;
    }
    return 0;
}

void LogRing::clear()
{
    oldest = nextSequence;
    head = tail = used = 0;
    for (Slot &slot : slots)
        slot = {};
}

} // namespace fw::storage
#endif // LOG_FILE
