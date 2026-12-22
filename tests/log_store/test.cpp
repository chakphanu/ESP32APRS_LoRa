#undef NDEBUG
#include "storage/log_store.h"
#include <esp_heap_caps.h>
#include <freertos/task.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace fw::storage;
using Result = LogStore::Result;

namespace {

void resetHeap(bool psram, bool internal)
{
    heapMock.psram = psram;
    heapMock.internal = internal;
    heapMock.psramCalls = heapMock.internalCalls = heapMock.live = 0;
}

Result push(LogStore &store, LogKind kind, const std::string &header, const std::string &row,
            uint32_t now = 0)
{
    return store.push(kind, header.data(), header.size(), row.data(), row.size(), now);
}

std::vector<std::string> readAll(LogStore &store, LogKind kind)
{
    std::vector<std::string> lines;
    char line[logLineCapacity];
    LogCursor cursor = store.open(kind);
    while (const size_t length = store.next(cursor, line))
        lines.emplace_back(line, length);
    return lines;
}

using Lines = std::vector<std::string>;

void allocation()
{
    // Nothing is allocated by an idle store or by its readers.
    resetHeap(true, true);
    LogStore psram;
    assert(readAll(psram, LogKind::Tracker).empty());
    psram.clear();
    assert(psram.stats().capacity == 0 && heapMock.psramCalls == 0 && heapMock.internalCalls == 0);

    for (int i = 0; i < 3; ++i)
        assert(push(psram, LogKind::Tracker, "head", "row") == Result::Stored);
    assert(heapMock.psramCalls == 1 && heapMock.internalCalls == 0);
    assert(psram.stats().capacity == LogStore::psramBytes && psram.stats().rows[0] == 3);

    resetHeap(false, true);
    LogStore internal;
    assert(push(internal, LogKind::Digi, "head", "row") == Result::Stored);
    assert(push(internal, LogKind::Digi, "head", "row") == Result::Stored);
    assert(heapMock.psramCalls == 1 && heapMock.internalCalls == 1 && heapMock.live == 1);
    assert(internal.stats().capacity == LogStore::internalBytes);
}

void allocationFailure()
{
    resetHeap(false, false);
    LogStore store;
    const uint32_t start = 0u - 1000; // The retry time crosses the millis() wrap.
    assert(push(store, LogKind::IGate, "head", "one", start) == Result::NoMemory);
    heapMock.internal = true;
    assert(push(store, LogKind::IGate, "head", "two", start + LogStore::retryMs - 1) == Result::NoMemory);
    assert(heapMock.psramCalls == 1 && heapMock.internalCalls == 1);
    assert(store.stats().unallocated == 2 && store.stats().capacity == 0);
    assert(push(store, LogKind::IGate, "head", "three", start + LogStore::retryMs) == Result::Stored);
    assert(heapMock.internalCalls == 2 && store.stats().unallocated == 2);
    assert(readAll(store, LogKind::IGate) == (Lines{"head", "three"}));
}

void counters()
{
    resetHeap(false, true);
    LogStore store;
    assert(push(store, LogKind::Weather, "head", "") == Result::Rejected);
    assert(push(store, LogKind::Weather, "", "row") == Result::Rejected);
    assert(push(store, LogKind::Weather, "head", std::string(logLineCapacity, 'x')) == Result::Rejected);
    assert(store.stats().rejected == 3 && store.stats().bytesUsed == 0);

    const std::string row(500, 'r');
    assert(push(store, LogKind::Weather, "head", row) == Result::Stored);
    char line[logLineCapacity];
    LogCursor cursor = store.open(LogKind::Weather);
    assert(store.next(cursor, line) == 4 && !std::strcmp(line, "head"));
    for (int i = 0; i < 40; ++i)
        assert(push(store, LogKind::Weather, "head", row) == Result::Stored);
    const LogStats full = store.stats();
    assert(full.rows[size_t(LogKind::Weather)] + full.evicted == 41 && full.evicted > 0);
    assert(full.bytesUsed <= full.capacity);
    assert(store.next(cursor, line) == 0 && store.next(cursor, line) == 0);
    assert(cursor.lost == 1);

    store.clear();
    assert(store.stats().bytesUsed == 0 && readAll(store, LogKind::Weather).empty());
    assert(push(store, LogKind::Weather, "head", "last") == Result::Stored);
    assert(readAll(store, LogKind::Weather) == (Lines{"head", "last"}));
    assert(heapMock.internalCalls == 1);
}

// Two tasks log for the first time at once: one block stays, the other is freed.
void firstUse()
{
    for (int round = 0; round < 200; ++round)
    {
        resetHeap(round % 2, true);
        LogStore store;
        std::thread other([&] { assert(push(store, LogKind::Digi, "digi", "d") == Result::Stored); });
        assert(push(store, LogKind::Tracker, "trk", "t") == Result::Stored);
        other.join();
        assert(heapMock.live == 1);
        assert(readAll(store, LogKind::Tracker) == (Lines{"trk", "t"}));
        assert(readAll(store, LogKind::Digi) == (Lines{"digi", "d"}));
    }
}

// Readers stand back from the start of a push, not only for its last lock.
void readersYield()
{
    resetHeap(true, true);
    LogStore store;
    std::thread reader;
    duringMalloc = [&] {
        const unsigned before = taskDelays;
        reader = std::thread([&] { readAll(store, LogKind::Digi); });
        for (int i = 0; i < 2000 && taskDelays == before; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        assert(taskDelays != before);
    };
    assert(push(store, LogKind::Digi, "digi", "d") == Result::Stored);
    duringMalloc = nullptr;
    reader.join();
}

// Row n of a kind: number, plan and a filler that depends on both.
std::string rowText(unsigned n, unsigned plan)
{
    return std::to_string(n) + "," + std::to_string(plan) + "," +
        std::string(20 + n * 7 % 300, char('a' + n % 26));
}

void producerAndReaders()
{
    resetHeap(false, true);
    LogStore store;
    std::atomic<bool> stop{false};
    std::atomic<unsigned> whole{0};

    const auto reader = [&](LogKind kind) {
        char line[logLineCapacity];
        while (!stop)
        {
            LogCursor cursor = store.open(kind);
            long last = -1;
            unsigned plan = ~0u;
            while (const size_t length = store.next(cursor, line))
            {
                assert(std::strlen(line) == length);
                if (line[0] == 'p')
                {
                    plan = std::stoul(line + 1);
                    continue;
                }
                const long n = std::stol(line);
                assert(n > last && plan == unsigned(n / 50) && rowText(n, plan) == line);
                last = n;
                ++whole;
            }
        }
    };
    std::thread readers[] = {
        std::thread(reader, LogKind::Tracker),
        std::thread(reader, LogKind::Weather),
        std::thread([&] {
            while (!stop)
            {
                const LogStats stats = store.stats();
                assert(stats.bytesUsed <= stats.capacity);
                std::this_thread::yield();
            }
        }),
    };
    // Keep going until the readers have seen rows, however they are scheduled.
    unsigned n = 0;
    for (; n < 6000 || whole < 2000; ++n)
    {
        if (n % 1000 == 999)
            store.clear();
        const std::string header = "p" + std::to_string(n / 50);
        assert(push(store, LogKind::Tracker, header, rowText(n, n / 50)) == Result::Stored);
        assert(push(store, LogKind::Weather, header, rowText(n, n / 50)) == Result::Stored);
        if (n % 8 == 0)
            std::this_thread::yield();
    }
    stop = true;
    for (auto &thread : readers)
        thread.join();
    assert(store.stats().rejected == 0 && store.stats().unallocated == 0);
    assert(readAll(store, LogKind::Tracker).back() == rowText(n - 1, (n - 1) / 50));
}

} // namespace

int main()
{
    allocation();
    allocationFailure();
    counters();
    firstUse();
    readersYield();
    producerAndReaders();
    std::puts("log store passed");
}
