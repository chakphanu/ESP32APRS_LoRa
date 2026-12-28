// Takes every line of log_printf() into the history. Nothing here logs, or a line would
// feed itself.
#include "app/log_lines.h"

#include "log_buffer.h"
#include "app/memory_ledger.h"

#include <Arduino.h>
#include <cstdarg>
#include <cstdio>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <new>

extern "C" int log_printfv(const char *format, va_list arg); // esp32-hal-uart.c

namespace fw::logging {
namespace {

constexpr const char *owner = "Log lines (syslog, Logging)";

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
LineBuffer *lines = nullptr; // Under mux, as the two below.
unsigned writers = 0;        // Lines that are claimed and not published.
bool stopping = false;       // The last of them frees the buffer.

LineBuffer *kept() { return stopping ? nullptr : lines; }

// Under mux. The caller frees the answer outside of it.
LineBuffer *takeUnused()
{
    if (!stopping || writers)
        return nullptr;
    LineBuffer *const unused = lines;
    lines = nullptr;
    stopping = false;
    return unused;
}

void release(LineBuffer *unused)
{
    if (!unused)
        return;
    fw::memory::noteMemory(owner, fw::memory::Kind::Heap, 0);
    heap_caps_free(unused); // It has nothing to destroy.
}

void capture(const char *format, va_list arg)
{
    if (xPortInIsrContext())
        return;
    // The core prints its report of the chip in pieces without a level. They would take
    // the place of the first lines of the firmware.
    const uint8_t severity = severityOf(format);
    if (!severity)
        return;
    const uint32_t now = millis();
    LineBuffer::Claim claim{nullptr, 0};
    portENTER_CRITICAL(&mux);
    LineBuffer *const buffer = kept();
    if (buffer)
        claim = buffer->claim(now);
    writers += claim.line != nullptr;
    portEXIT_CRITICAL(&mux);
    if (!claim.line)
        return;
    // Into the buffer at once: no second buffer on the stack of the caller.
    const int length = vsnprintf(claim.line->text, sizeof(claim.line->text), format, arg);
    const LineBuffer::Content content = LineBuffer::contentOf(claim.line->text, length < 0 ? 0 : length);
    portENTER_CRITICAL(&mux);
    buffer->publish(claim, content, severity);
    --writers;
    LineBuffer *const unused = takeUnused();
    portEXIT_CRITICAL(&mux);
    release(unused);
}

} // namespace

uint8_t severityOf(const char *line)
{
    for (unsigned i = 0; i < 32 && line[i]; ++i)
    {
        if (line[i] != ']' || line[i + 1] != '[' || !line[i + 2] || line[i + 3] != ']')
            continue;
        switch (line[i + 2])
        {
        case 'E': return errorSeverity;
        case 'W': return warningSeverity;
        case 'I': return infoSeverity;
        case 'D':
        case 'V': return debugSeverity;
        }
    }
    return 0;
}

void start()
{
    portENTER_CRITICAL(&mux);
    stopping = false;
    const bool there = lines != nullptr;
    portEXIT_CRITICAL(&mux);
    if (there)
        return;
    // Internal RAM: a line is copied out inside a critical section.
    void *const memory = heap_caps_malloc(sizeof(LineBuffer), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!memory)
        return;
    LineBuffer *const fresh = new (memory) LineBuffer;
    portENTER_CRITICAL(&mux);
    const bool first = !lines; // Another task may have been first.
    if (first)
        lines = fresh;
    portEXIT_CRITICAL(&mux);
    if (first)
        fw::memory::noteBlock(owner, memory, sizeof(LineBuffer));
    else
        heap_caps_free(memory);
}

void stop()
{
    portENTER_CRITICAL(&mux);
    stopping = lines != nullptr;
    LineBuffer *const unused = takeUnused();
    portEXIT_CRITICAL(&mux);
    release(unused);
}

bool next(uint32_t after, Line &out)
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&mux);
    const LineBuffer *const buffer = kept();
    const bool found = buffer && buffer->next(after, now, out);
    portEXIT_CRITICAL(&mux);
    return found;
}

uint32_t newest()
{
    portENTER_CRITICAL(&mux);
    const LineBuffer *const buffer = kept();
    const uint32_t number = buffer ? buffer->newest() : 0;
    portEXIT_CRITICAL(&mux);
    return number;
}

void endStart()
{
    portENTER_CRITICAL(&mux);
    if (LineBuffer *const buffer = kept())
        buffer->endStart();
    portEXIT_CRITICAL(&mux);
}

namespace {
// Before setup(), for the lines of the core. setup() gives it back when nothing reads them.
[[maybe_unused]] const bool begun = (start(), true);
} // namespace

} // namespace fw::logging

// The linker gives this every call of log_printf() (--wrap). The serial line is that of the core.
extern "C" int __wrap_log_printf(const char *format, ...)
{
    va_list arg, copy;
    va_start(arg, format);
    va_copy(copy, arg);
    const int length = log_printfv(format, arg);
    fw::logging::capture(format, copy);
    va_end(copy);
    va_end(arg);
    return length;
}
