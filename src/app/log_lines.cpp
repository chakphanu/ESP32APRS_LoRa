// Takes every line of log_printf() into the history. Nothing here logs, or a line would
// feed itself.
#include "app/log_lines.h"

#include "log_buffer.h"
#include "app/memory_ledger.h"

#include <Arduino.h>
#include <cstdarg>
#include <cstdio>
#include <freertos/FreeRTOS.h>

extern "C" int log_printfv(const char *format, va_list arg); // esp32-hal-uart.c

namespace fw::logging {
namespace {

LineBuffer lines;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
[[maybe_unused]] const bool noted =
    (fw::memory::noteMemory("Log lines (syslog, Logging)", fw::memory::Kind::Fixed, sizeof(lines)), true);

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
    portENTER_CRITICAL(&mux);
    const LineBuffer::Claim claim = lines.claim(now);
    portEXIT_CRITICAL(&mux);
    if (!claim.line)
        return;
    // Into the buffer at once: no second buffer on the stack of the caller.
    const int length = vsnprintf(claim.line->text, sizeof(claim.line->text), format, arg);
    const LineBuffer::Content content = LineBuffer::contentOf(claim.line->text, length < 0 ? 0 : length);
    portENTER_CRITICAL(&mux);
    lines.publish(claim, content, severity);
    portEXIT_CRITICAL(&mux);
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

bool next(uint32_t after, Line &out)
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&mux);
    const bool found = lines.next(after, now, out);
    portEXIT_CRITICAL(&mux);
    return found;
}

uint32_t newest()
{
    portENTER_CRITICAL(&mux);
    const uint32_t number = lines.newest();
    portEXIT_CRITICAL(&mux);
    return number;
}

void endStart()
{
    portENTER_CRITICAL(&mux);
    lines.endStart();
    portEXIT_CRITICAL(&mux);
}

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
