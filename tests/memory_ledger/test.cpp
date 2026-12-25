// The memory ledger, the estimate around a start and the stacks of the other tasks.
#include "app/memory_ledger.h"
#include "app/task_stacks.h"
#include "system_stacks.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <new>
#include <string>
#include <thread>

using fw::memory::Kind;
using fw::memory::noteMemory;
using fw::memory::Row;

static uint32_t stackBytes = 0;
uint32_t knownStackBytes() { return stackBytes; }

static bool noMemory = false;
void *operator new[](std::size_t size, const std::nothrow_t &) noexcept
{
    if (noMemory)
        return nullptr;
    try
    {
        return ::operator new[](size);
    }
    catch (const std::bad_alloc &)
    {
        return nullptr;
    }
}

// -1: no such row.
static long long bytesOf(const char *owner, Kind kind)
{
    Row rows[fw::memory::ledgerRows];
    const size_t count = fw::memory::readMemory(rows);
    long long found = -1;
    for (size_t i = 0; i < count; ++i)
        if (rows[i].kind == kind && !std::strcmp(rows[i].owner, owner))
        {
            assert(found < 0); // One row for each owner and kind.
            found = rows[i].bytes;
        }
    return found;
}

static size_t rowCount()
{
    Row rows[fw::memory::ledgerRows];
    return fw::memory::readMemory(rows);
}

static void testRows()
{
    assert(rowCount() == 0);
    noteMemory("A", Kind::Fixed, 0); // Nothing to remove.
    assert(rowCount() == 0);
    noteMemory("A", Kind::Fixed, 100);
    noteMemory("A", Kind::Heap, 200);
    assert(bytesOf("A", Kind::Fixed) == 100 && bytesOf("A", Kind::Heap) == 200 && rowCount() == 2);
    const std::string sameName = "A"; // The name counts, not where it lies.
    noteMemory(sameName.c_str(), Kind::Heap, 300);
    assert(bytesOf("A", Kind::Heap) == 300 && rowCount() == 2);
    noteMemory("A", Kind::Heap, 0);
    assert(bytesOf("A", Kind::Heap) == -1 && bytesOf("A", Kind::Fixed) == 100 && rowCount() == 1);
    noteMemory("A", Kind::Fixed, 0);
    assert(rowCount() == 0);
}

static void testFull()
{
    static char names[fw::memory::ledgerRows][8];
    for (size_t i = 0; i < fw::memory::ledgerRows; ++i)
    {
        std::snprintf(names[i], sizeof(names[i]), "n%zu", i);
        noteMemory(names[i], Kind::Psram, i + 1);
    }
    assert(rowCount() == fw::memory::ledgerRows && fw::memory::memoryNotesRefused() == 0);
    noteMemory("more", Kind::Heap, 1);
    noteMemory("more", Kind::Heap, 0); // A removal needs no room.
    assert(bytesOf("more", Kind::Heap) == -1 && fw::memory::memoryNotesRefused() == 1);
    noteMemory("n3", Kind::Psram, 99); // A row that is there can still change.
    assert(bytesOf("n3", Kind::Psram) == 99);
    noteMemory("n5", Kind::Psram, 0);
    noteMemory("more", Kind::Heap, 7);
    assert(bytesOf("more", Kind::Heap) == 7 && fw::memory::memoryNotesRefused() == 1);
    noteMemory("more", Kind::Heap, 0);
    for (size_t i = 0; i < fw::memory::ledgerRows; ++i)
        noteMemory(names[i], Kind::Psram, 0);
    assert(rowCount() == 0);
}

static void testBlocks()
{
    static char inside[64], outside[64];
    mockPsram = outside;
    mockPsramBytes = sizeof(outside);
    fw::memory::noteBlock("B", nullptr, 100);
    assert(rowCount() == 0);
    fw::memory::noteBlock("B", inside, 100);
    assert(bytesOf("B", Kind::Heap) == 100 && bytesOf("B", Kind::Psram) == -1);
    fw::memory::noteBlock("B", outside, 200);
    assert(bytesOf("B", Kind::Heap) == -1 && bytesOf("B", Kind::Psram) == 200);
    fw::memory::Blocks blocks;
    blocks.add(inside, 1);
    blocks.add(outside, 2);
    blocks.add(inside + 1, 4);
    blocks.add(nullptr, 8);
    blocks.note("B");
    assert(bytesOf("B", Kind::Heap) == 5 && bytesOf("B", Kind::Psram) == 2);
    fw::memory::noteBlock("B", nullptr, 0);
    assert(rowCount() == 0);
    mockPsram = nullptr;
}

static void testEstimate()
{
    mockFreeHeap = 100000;
    {
        const fw::memory::Estimate estimate("WiFi");
        mockFreeHeap -= 5000;
    }
    assert(bytesOf("WiFi", Kind::Estimate) == 5000);
    { // Nothing taken, or more free than before: the last value stays.
        const fw::memory::Estimate estimate("WiFi");
        mockFreeHeap += 10;
    }
    assert(bytesOf("WiFi", Kind::Estimate) == 5000);
    { // What is noted by size meanwhile, and new stacks, are counted there.
        noteMemory("moves", Kind::Heap, 4000);
        const fw::memory::Estimate estimate("Web");
        mockFreeHeap -= 20000;
        noteMemory("block", Kind::Heap, 3000);
        noteMemory("moves", Kind::Heap, 4500);
        noteMemory("outside", Kind::Psram, 900);
        stackBytes += 8192;
    }
    assert(bytesOf("Web", Kind::Estimate) == 20000 - 3000 - 500 - 8192);
    { // All of it is noted already.
        const fw::memory::Estimate estimate("none");
        mockFreeHeap -= 100;
        noteMemory("block", Kind::Heap, 3100);
    }
    assert(bytesOf("none", Kind::Estimate) == -1);
    {
        const fw::memory::Estimate estimate("off", false);
        mockFreeHeap -= 100;
    }
    assert(bytesOf("off", Kind::Estimate) == -1);
    for (const char *owner : {"block", "moves"})
        noteMemory(owner, Kind::Heap, 0);
    noteMemory("outside", Kind::Psram, 0);
    for (const char *owner : {"WiFi", "Web"})
        noteMemory(owner, Kind::Estimate, 0);
}

static void testThreads()
{
    std::atomic<bool> stop{false};
    const auto writer = [](const char *owner) {
        for (int i = 1; i <= 2000; ++i)
        {
            noteMemory(owner, Kind::Heap, i);
            if (i % 7 == 0)
                noteMemory(owner, Kind::Heap, 0);
        }
        noteMemory(owner, Kind::Heap, 2000);
    };
    std::thread reader([&stop] {
        while (!stop)
        {
            Row rows[fw::memory::ledgerRows];
            const size_t count = fw::memory::readMemory(rows);
            assert(count <= 2);
            for (size_t i = 0; i < count; ++i)
                assert(rows[i].owner && rows[i].bytes >= 1 && rows[i].bytes <= 2000);
        }
    });
    std::thread one(writer, "one"), two(writer, "two");
    one.join();
    two.join();
    stop = true;
    reader.join();
    assert(bytesOf("one", Kind::Heap) == 2000 && bytesOf("two", Kind::Heap) == 2000);
    noteMemory("one", Kind::Heap, 0);
    noteMemory("two", Kind::Heap, 0);
}

static void testSystemStacks()
{
    assert(systemStackSize("IDLE1") == 1536 && systemStackSize("ipc0") == 2048 && systemStackSize("esp_timer") == 8704);
    assert(systemStackSize("async_tcp") == 8192 && systemStackSize("web_job") == webJobStackBytes);
    assert(systemStackSize("wifi") == 0 && systemStackSize("") == 0);

    mockTasks = {{"loopTask", 100}, {"IDLE0", 700}, {"wifi", 70000}, {"taskAPRS", 10}, {"a name that is long", 5}};
    SystemStack out[systemStackRows];
    assert(!systemStacksWanted());
    assert(copySystemStacks(out) == 0);                  // Before the first measurement.
    assert(systemStacksWanted() && !systemStacksWanted()); // One for each look.
    const TaskHandle_t ours[] = {&mockTasks[0], nullptr, &mockTasks[3]};
    noMemory = true;
    measureSystemStacks(ours, 3);
    assert(copySystemStacks(out) == 0);
    noMemory = false;
    measureSystemStacks(ours, 3);
    assert(copySystemStacks(out) == 3);
    assert(!std::strcmp(out[0].name, "IDLE0") && out[0].free == 700);
    assert(!std::strcmp(out[1].name, "wifi") && out[1].free == 65535);
    assert(!std::strcmp(out[2].name, "a name that is ") && out[2].free == 5);
    noMemory = true; // The last measurement stays.
    measureSystemStacks(ours, 3);
    assert(copySystemStacks(out) == 3);
    noMemory = false;
    assert(existingSystemStackBytes() == 1536);

    mockTasks.assign(systemStackRows + 5, {"tiT", 1});
    measureSystemStacks(nullptr, 0);
    assert(copySystemStacks(out) == systemStackRows);
}

int main()
{
    testRows();
    testFull();
    testBlocks();
    testEstimate();
    testThreads();
    testSystemStacks();
    puts("Memory ledger passed");
}
