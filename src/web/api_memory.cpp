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

void describeRam(JsonObject &json)
{
    if (chip::sramBytes)
        json.number("sram", chip::sramBytes);
    json.number("code", spanOf(_iram_start, _iram_end));
    json.number("data", spanOf(_data_start, _data_end) + spanOf(_bss_start, _bss_end));
    json.number("heap", ESP.getHeapSize());
    json.number("free", ESP.getFreeHeap());
    json.number("least", ESP.getMinFreeHeap());
    json.number("block", ESP.getMaxAllocHeap());
    // A part of the heap, but not of the SRAM.
    json.number("rtc_heap", heap_caps_get_total_size(MALLOC_CAP_RTCRAM));
    json.number("rtc_free", heap_caps_get_free_size(MALLOC_CAP_RTCRAM));
    json.number("psram", ESP.getPsramSize());
    json.number("psram_free", ESP.getFreePsram());
    json.number("restart_below", restartBelowHeap);
}

void describeLedger(JsonObject &json)
{
    static constexpr const char *kinds[] = {"fixed", "heap", "psram", "estimate"};
    memory::Row rows[memory::ledgerRows];
    const size_t count = memory::readMemory(rows);
    json.beginList("ledger");
    for (size_t i = 0; i < count; ++i)
    {
        json.beginItem();
        json.text("owner", rows[i].owner);
        json.text("kind", kinds[unsigned(rows[i].kind)]);
        json.number("bytes", rows[i].bytes);
        json.endItem();
    }
    json.endList();
    json.number("refused", memory::memoryNotesRefused());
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

void describeStacks(JsonObject &json)
{
    json.beginList("stacks");
    for (unsigned i = 0; i < taskStackCount; ++i)
    {
        const TaskStack stack = taskStack(i);
        if (stack.size)
            describeStack(json, stack.name, stack.free, stack.size);
    }
    SystemStack others[systemStackRows];
    const unsigned count = copySystemStacks(others);
    for (unsigned i = 0; i < count; ++i)
        describeStack(json, others[i].name, others[i].free, systemStackSize(others[i].name));
    json.endList();
}

void sendMemory(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return askLogin(request);
    fw::power::noteStandbyActivity();
    // Each byte of the name of a task may need six characters.
    constexpr size_t capacity = 1024 + 96 * memory::ledgerRows + 160 * (taskStackCount + systemStackRows);
    const std::shared_ptr<char[]> text(new (std::nothrow) char[capacity]);
    if (!text)
        return sendBusy(request);
    JsonObject json(text.get(), capacity);
    describeRam(json);
    describeLedger(json);
    describeStacks(json);
    const size_t length = json.finish();
    if (!length)
        return sendProblem(request, 500, problems::answerTooLong);
    sendText(request, text, length);
}

} // namespace

void registerMemoryApi(AsyncWebServer &server)
{
    server.on("/api/v1/memory", HTTP_GET, sendMemory);
}

} // namespace fw::web
