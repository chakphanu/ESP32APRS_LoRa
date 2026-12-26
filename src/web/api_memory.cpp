#include "api_memory.h"
#include "api_reply.h"
#include "json_object.h"
#include "login.h"
#include "app/low_memory.h"
#include "app/memory_ledger.h"
#include "app/power_activity.h"
#include "app/task_stacks.h"
#include "core/chip.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <iterator>
#include <memory>
#include <new>

// Of the linker script: the code that runs from RAM, and the static data.
extern "C" char _iram_start[], _iram_end[], _data_start[], _data_end[], _bss_start[], _bss_end[];

namespace fw::web {
namespace {

long long spanOf(const char *start, const char *end) { return reinterpret_cast<uintptr_t>(end) - reinterpret_cast<uintptr_t>(start); }

// Ledger owners and application task names are literals. System task names
// are copied into the snapshot. Never sample a changing heap twice for one reply.
struct MemorySnapshot
{
    size_t heap = ESP.getHeapSize(), free = ESP.getFreeHeap();
    size_t least = ESP.getMinFreeHeap(), block = ESP.getMaxAllocHeap();
    size_t rtcHeap = heap_caps_get_total_size(MALLOC_CAP_RTCRAM);
    size_t rtcFree = heap_caps_get_free_size(MALLOC_CAP_RTCRAM);
    size_t psram = ESP.getPsramSize(), psramFree = ESP.getFreePsram();
    memory::Row rows[memory::ledgerRows];
    size_t count = memory::readMemory(rows);
    uint32_t refused = memory::memoryNotesRefused();
    TaskStack tasks[taskStackCount];
    SystemStack others[systemStackRows];
    unsigned otherCount = copySystemStacks(others);

    MemorySnapshot()
    {
        for (unsigned i = 0; i < taskStackCount; ++i)
            tasks[i] = taskStack(i);
    }
};

void describeRam(JsonObject &json, const MemorySnapshot &ram)
{
    if (chip::sramBytes)
        json.number("sram", chip::sramBytes);
    json.number("code", spanOf(_iram_start, _iram_end));
    json.number("data", spanOf(_data_start, _data_end) + spanOf(_bss_start, _bss_end));
    json.number("heap", ram.heap);
    json.number("free", ram.free);
    json.number("least", ram.least);
    json.number("block", ram.block);
    // A part of the heap, but not of the SRAM.
    json.number("rtc_heap", ram.rtcHeap);
    json.number("rtc_free", ram.rtcFree);
    json.number("psram", ram.psram);
    json.number("psram_free", ram.psramFree);
    json.number("restart_below", restartBelowHeap);
}

void describeLedger(JsonObject &json, const MemorySnapshot &ram)
{
    static constexpr const char *kinds[] = {"fixed", "heap", "psram"};
    const auto &rows = ram.rows;
    json.beginList("ledger");
    for (size_t i = 0; i < ram.count; ++i)
    {
        json.beginItem();
        json.text("owner", rows[i].owner);
        json.text("kind", kinds[unsigned(rows[i].kind)]);
        json.number("bytes", rows[i].bytes);
        json.endItem();
    }
    json.endList();
    json.number("refused", ram.refused);
}

void describeStack(JsonObject &json, const char *name, uint32_t free, uint32_t size)
{
    json.beginItem();
    json.text("name", name);
    json.number("free", free);
    if (size)
        json.number("size", size);
    json.endItem();
}

void describeStacks(JsonObject &json, const MemorySnapshot &ram)
{
    json.beginList("stacks");
    for (const TaskStack &stack : ram.tasks)
        if (stack.size)
            describeStack(json, stack.name, stack.free, stack.size);
    for (unsigned i = 0; i < ram.otherCount; ++i)
    {
        const auto &stack = ram.others[i];
        describeStack(json, stack.name, stack.free, systemStackSize(stack.name));
    }
    json.endList();
}

void sendMemory(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    // Each byte of the name of a task may need six characters.
    constexpr size_t capacity = 1024 + 96 * memory::ledgerRows + 160 * (taskStackCount + systemStackRows);
    const std::unique_ptr<const MemorySnapshot> snapshot(new (std::nothrow) MemorySnapshot);
    if (!snapshot)
        return sendBusy(request);
    sendSizedJson(request, capacity, [&](char *out, size_t room) {
        JsonObject json(out, room);
        describeRam(json, *snapshot);
        describeLedger(json, *snapshot);
        describeStacks(json, *snapshot);
        return json.finish();
    });
}

} // namespace

void registerMemoryApi(AsyncWebServer &server)
{
    server.on("/api/v1/memory", HTTP_GET, sendMemory);
}

} // namespace fw::web
