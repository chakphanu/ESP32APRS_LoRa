// The memory ledger and the stacks of the other tasks.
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

    mockTasks = {{"loopTask", 100}, {"IDLE0", 700}, {"wifi", 70000}, {"taskAPRS", 10}, {"unknown", 5, UINT32_MAX}};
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
    assert(!std::strcmp(out[2].name, "Task 4294967295") && out[2].free == 5);
    noMemory = true; // The last measurement stays.
    measureSystemStacks(ours, 3);
    assert(copySystemStacks(out) == 3);
    noMemory = false;

    // A job ends and its handle is immediately reused under another name.
    mockTasks = {{"web_job", 91, 42}};
    for (unsigned pass = 0; pass < 4; ++pass)
    {
        mockTasks[0] = {"web_job", 91, 42 + pass};
        measureSystemStacks(nullptr, 0);
        assert(copySystemStacks(out) == 1 && !std::strcmp(out[0].name, "web_job"));
        afterSnapshot = [] { mockTasks[0] = {"wifi", 800, 99}; };
        measureSystemStacks(nullptr, 0);
        afterSnapshot = nullptr;
        assert(copySystemStacks(out) == 1 && out[0].free == 91);
        assert(out[0].name == "Task " + std::to_string(42 + pass));
    }

    mockTasks.assign(systemStackRows + 5, {"tiT", 1});
    measureSystemStacks(nullptr, 0);
    assert(copySystemStacks(out) == systemStackRows);
}

int main()
{
    testRows();
    testFull();
    testBlocks();
    testThreads();
    testSystemStacks();
    puts("Memory ledger passed");
}
