#undef NDEBUG
#include "storage/log_ring.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace fw::storage;

namespace {

constexpr size_t entryHead = 12;

// An exact-size heap block, so ASan sees any access past the ring.
struct Fixture {
    std::unique_ptr<uint32_t[]> memory;
    LogRing ring;

    explicit Fixture(size_t dataBytes)
        : memory(new uint32_t[(LogRing::headerBytes + dataBytes) / 4])
    {
        assert(dataBytes % 4 == 0);
        assert(ring.attach(memory.get(), LogRing::headerBytes + dataBytes));
        assert(ring.capacity() == dataBytes);
    }

    bool push(LogKind kind, const std::string &header, const std::string &row)
    {
        return ring.push(kind, header.data(), header.size(), row.data(), row.size());
    }

    std::string read(LogCursor &cursor) const
    {
        char line[logLineCapacity];
        const size_t length = ring.next(cursor, line);
        assert(line[length] == '\0');
        return std::string(line, length);
    }

    std::vector<std::string> readAll(LogKind kind) const
    {
        std::vector<std::string> lines;
        LogCursor cursor = ring.open(kind);
        for (std::string line = read(cursor); !line.empty(); line = read(cursor))
            lines.push_back(line);
        assert(cursor.lost == 0);
        return lines;
    }
};

using Lines = std::vector<std::string>;

// Row text whose entry takes exactly size bytes in the ring.
std::string rowOf(size_t size, char fill) { return std::string(size - entryHead, fill); }

void limits()
{
    LogRing ring;
    char line[logLineCapacity];
    LogCursor cursor = ring.open(LogKind::Tracker);
    assert(!ring.push(LogKind::Tracker, "h", 1, "r", 1) && ring.next(cursor, line) == 0);
    std::vector<uint32_t> memory(LogRing::minimumBytes / 4);
    assert(!ring.attach(nullptr, 65536) && !ring.attach(memory.data(), LogRing::minimumBytes - 1));
    assert(!ring.attached());

    // The largest lines fit even the smallest ring; the row pushes its own
    // header out into the slot.
    Fixture small(LogRing::minimumBytes - LogRing::headerBytes);
    const std::string header(logLineCapacity - 1, 'h');
    const std::string row(logLineCapacity - 1, 'r');
    for (int i = 0; i < 3; ++i)
    {
        assert(small.push(LogKind::Weather, header, row));
        assert(small.readAll(LogKind::Weather) == (Lines{header, row}));
    }
    assert(small.ring.rows(LogKind::Weather) == 1 && small.ring.evictedRows() == 2);

    // Rejected lines leave the ring as it was.
    assert(!small.push(LogKind::Weather, header + "h", row));
    assert(!small.push(LogKind::Weather, header, row + "r"));
    assert(!small.push(LogKind::Weather, "", row) && !small.push(LogKind::Weather, header, ""));
    assert(!small.push(LogKind::Digi, std::string(logTelemetryHeaderCapacity, 'd'), row));
    assert(small.readAll(LogKind::Weather) == (Lines{header, row}));
    assert(small.push(LogKind::Digi, std::string(logTelemetryHeaderCapacity - 1, 'd'), "x"));
}

void wrapping()
{
    // The header and four rows leave remaining bytes at the end.
    for (size_t remaining : {0u, 4u, 8u, 28u})
    {
        Fixture f(1000);
        assert(f.push(LogKind::Tracker, "head", rowOf(240, 'a')));
        for (char fill : {'b', 'c'})
            assert(f.push(LogKind::Tracker, "head", rowOf(240, fill)));
        assert(f.push(LogKind::Tracker, "head", rowOf(1000 - 16 - 3 * 240 - remaining, 'd')));
        assert(f.ring.bytesUsed() == 1000 - remaining && f.ring.evictedRows() == 0);

        // The next row does not fit the remainder and starts at offset zero.
        assert(f.push(LogKind::Tracker, "head", rowOf(100, 'e')));
        assert(f.ring.evictedRows() == 1);
        assert(f.readAll(LogKind::Tracker) ==
               (Lines{"head", rowOf(240, 'b'), rowOf(240, 'c'),
                      rowOf(1000 - 16 - 3 * 240 - remaining, 'd'), rowOf(100, 'e')}));

        // One long row evicts several entries and the pad between them.
        assert(f.push(LogKind::Tracker, "head", rowOf(640, 'f')));
        const Lines lines = f.readAll(LogKind::Tracker);
        assert(lines.front() == "head" && lines.back() == rowOf(640, 'f'));
        assert(lines.size() == 1 + f.ring.rows(LogKind::Tracker));
    }

    // Evicted pads are free again: the ring keeps holding what fits.
    Fixture f(1000);
    for (int i = 0; i < 40; ++i)
    {
        assert(f.push(LogKind::Tracker, "head", rowOf(240, 'a')));
        assert(i < 8 || f.ring.rows(LogKind::Tracker) == 4);
        assert(f.ring.bytesUsed() <= 1000);
    }
}

void headersFollowRows()
{
    Fixture f(1000);
    assert(f.push(LogKind::Tracker, "one", "a1"));
    assert(f.push(LogKind::Tracker, "one", "a2"));
    assert(f.push(LogKind::Digi, "digi", "d1"));
    assert(f.push(LogKind::Tracker, "two", "b1"));
    assert(f.push(LogKind::Tracker, "one", "a3"));
    assert(f.readAll(LogKind::Tracker) == (Lines{"one", "a1", "a2", "two", "b1", "one", "a3"}));
    assert(f.readAll(LogKind::Digi) == (Lines{"digi", "d1"}));
    assert(f.readAll(LogKind::IGate).empty());
    assert(f.ring.rows(LogKind::Tracker) == 4 && f.ring.rows(LogKind::Digi) == 1);

    // Another kind evicts everything but keeps no stale rows of this one.
    for (int i = 0; i < 20; ++i)
        assert(f.push(LogKind::Weather, "wx", rowOf(200, 'w')));
    assert(f.readAll(LogKind::Tracker).empty() && f.ring.rows(LogKind::Tracker) == 0);
    // The header is known from the slot and is not stored again.
    const size_t before = f.ring.rows(LogKind::Weather);
    assert(f.push(LogKind::Tracker, "one", "a4"));
    assert(f.readAll(LogKind::Tracker) == (Lines{"one", "a4"}));
    assert(f.ring.rows(LogKind::Weather) + 1 >= before);

    f.ring.clear();
    assert(f.readAll(LogKind::Tracker).empty() && f.ring.bytesUsed() == 0);
    assert(f.push(LogKind::Tracker, "one", "a5"));
    assert(f.readAll(LogKind::Tracker) == (Lines{"one", "a5"}));
}

void readers()
{
    // A reader sees only the lines present when it opened.
    Fixture f(1000);
    assert(f.push(LogKind::Tracker, "one", "a1") && f.push(LogKind::Tracker, "one", "a2"));
    LogCursor cursor = f.ring.open(LogKind::Tracker);
    assert(f.push(LogKind::Tracker, "one", "a3"));
    assert(f.read(cursor) == "one" && f.read(cursor) == "a1" && f.read(cursor) == "a2");
    assert(f.read(cursor).empty() && f.read(cursor).empty() && cursor.lost == 0);

    // Eviction past a header the reader has not seen: the row that follows
    // still gets it.
    f.ring.clear();
    assert(f.push(LogKind::Tracker, "one", rowOf(200, 'a')));
    assert(f.push(LogKind::Tracker, "two", rowOf(200, 'b')));
    assert(f.push(LogKind::Tracker, "two", rowOf(200, 'c')));
    assert(f.push(LogKind::Tracker, "two", rowOf(200, 'd')));
    cursor = f.ring.open(LogKind::Tracker);
    assert(f.read(cursor) == "one" && f.read(cursor) == rowOf(200, 'a'));
    assert(f.push(LogKind::Digi, "digi", rowOf(560, 'x')));
    assert(f.read(cursor) == "two");
    assert(f.read(cursor) == rowOf(200, 'd') && f.read(cursor).empty() && cursor.lost == 2);

    // Everything the reader wanted is gone.
    cursor = f.ring.open(LogKind::Tracker);
    for (int i = 0; i < 5; ++i)
        assert(f.push(LogKind::Digi, "digi", rowOf(400, 'x')));
    assert(f.read(cursor).empty() && cursor.lost == 1);

    cursor = f.ring.open(LogKind::Digi);
    assert(f.read(cursor) == "digi");
    f.ring.clear();
    assert(f.push(LogKind::Digi, "digi", "new"));
    assert(f.read(cursor).empty() && cursor.lost == 2);
}

void newestRows()
{
    Fixture f(1000);
    for (const char *row : {"a1", "a2", "a3", "a4"})
        assert(f.push(LogKind::Tracker, row[1] < '3' ? "one" : "two", row));
    assert(f.push(LogKind::Digi, "digi", "d1"));
    const auto last = [&](uint32_t wanted, unsigned steps) {
        LogCursor cursor = f.ring.open(LogKind::Tracker);
        while (!f.ring.skip(cursor, wanted, steps))
            ;
        Lines lines;
        for (std::string line = f.read(cursor); !line.empty(); line = f.read(cursor))
            lines.push_back(line);
        return lines;
    };
    for (unsigned steps : {1u, 2u, 100u})
    {
        assert(last(0, steps).empty());
        assert(last(1, steps) == (Lines{"two", "a4"}));
        assert(last(3, steps) == (Lines{"one", "a2", "two", "a3", "a4"}));
        assert(last(9, steps) == (Lines{"one", "a1", "a2", "two", "a3", "a4"}));
    }
    // Rows evicted between two steps count as passed over.
    LogCursor cursor = f.ring.open(LogKind::Tracker);
    assert(!f.ring.skip(cursor, 1, 1));
    f.ring.clear();
    assert(f.ring.skip(cursor, 1, 1) && f.read(cursor).empty());
}

struct Pushed {
    LogKind kind;
    std::string header;
    std::string row;
};

struct Reader {
    LogCursor cursor;
    size_t first;       // History index of the oldest row at open.
    size_t end;         // History size at open.
    std::string header; // Last header read.
    size_t rows = 0;
    size_t last = 0;    // History index after the last row read.
};

// The ring always holds the newest rows of the push history, each under its
// own header, whatever the sizes and the wrap position are.
void random(unsigned seed)
{
    std::mt19937 rng(seed);
    const auto below = [&](unsigned n) { return unsigned(rng() % n); };
    Fixture f(660 + 4 * below(800));
    const size_t longest = below(3) ? 200 : 600;
    std::vector<Pushed> history;
    size_t cleared = 0;
    std::vector<Reader> open;
    std::string plans[logKindCount] = {"0", "0", "0", "0"};

    const auto retained = [&] {
        size_t rows = 0;
        for (size_t kind = 0; kind < logKindCount; ++kind)
            rows += f.ring.rows(LogKind(kind));
        assert(rows <= history.size() - cleared);
        return history.size() - rows;
    };

    for (int step = 0; step < 4000; ++step)
    {
        const LogKind kind = LogKind(below(logKindCount));
        if (below(30) == 0)
            plans[size_t(kind)] = std::string(1 + below(below(4) ? 20 : 160), 'A' + below(4));
        const std::string row = std::to_string(history.size()) + ":" + std::string(below(longest), 'r');
        const size_t oldest = retained();
        const size_t used = f.ring.bytesUsed();
        assert(f.push(kind, plans[size_t(kind)], row));
        history.push_back({kind, plans[size_t(kind)], row});
        // Nothing is evicted while there is room for both lines and a pad.
        if (used + 2 * (longest + 200) < f.ring.capacity())
            assert(retained() == oldest);
        assert(f.ring.bytesUsed() <= f.ring.capacity());
        assert(retained() < history.size());

        if (below(500) == 0)
        {
            f.ring.clear();
            cleared = history.size();
        }
        if (below(20) == 0 && open.size() < 4)
            open.push_back({f.ring.open(LogKind(below(logKindCount))), retained(), history.size(), {}});

        // Readers left behind get whole lines in order under the right header.
        for (size_t i = 0; i < open.size();)
        {
            Reader &reader = open[i];
            bool done = false;
            for (unsigned lines = below(4); lines-- && !done;)
            {
                const std::string line = f.read(reader.cursor);
                if (line.empty())
                    done = true;
                else if (line.find(':') == std::string::npos)
                {
                    assert(line != reader.header || reader.cursor.lost);
                    reader.header = line;
                }
                else
                {
                    const size_t index = std::stoul(line);
                    assert(index >= reader.last && index >= retained() && index < reader.end);
                    assert(history[index].kind == reader.cursor.kind && history[index].row == line);
                    assert(history[index].header == reader.header);
                    reader.last = index + 1;
                    ++reader.rows;
                }
            }
            if (!done)
            {
                ++i;
                continue;
            }
            size_t wanted = 0;
            for (size_t index = reader.first; index < reader.end; ++index)
                wanted += history[index].kind == reader.cursor.kind;
            assert(reader.rows + reader.cursor.lost == wanted);
            open.erase(open.begin() + i);
        }

        if (step % 16)
            continue;
        for (size_t each = 0; each < logKindCount; ++each)
        {
            Lines expected;
            std::string header;
            for (size_t index = retained(); index < history.size(); ++index)
            {
                if (size_t(history[index].kind) != each)
                    continue;
                if (history[index].header != header)
                    expected.push_back(header = history[index].header);
                expected.push_back(history[index].row);
            }
            assert(f.readAll(LogKind(each)) == expected);
        }
    }
    assert(f.ring.evictedRows() > 0);
}

} // namespace

int main()
{
    limits();
    wrapping();
    headersFollowRows();
    readers();
    newestRows();
    for (unsigned seed = 0; seed < 60; ++seed)
        random(seed);
    std::puts("log ring passed");
}
