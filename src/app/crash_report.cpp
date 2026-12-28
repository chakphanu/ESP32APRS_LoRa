#include "app/crash_report.h"
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <esp_core_dump.h>
#include <esp_partition.h>
#include <iterator>
#include <memory>
#include <new>

namespace {

class Line
{
public:
    explicit Line(char (&text)[crashReportSize]) : text_(text) {}
    __attribute__((format(printf, 2, 3))) void add(const char *format, ...)
    {
        va_list values;
        va_start(values, format);
        const int length = std::vsnprintf(text_ + used_, crashReportSize - used_, format, values);
        va_end(values);
        if (length > 0)
            used_ = std::min(used_ + size_t(length), crashReportSize - 1);
    }

private:
    char *text_;
    size_t used_ = 0;
};

void addTrace(Line &line, const esp_core_dump_summary_t &crash)
{
#if CONFIG_IDF_TARGET_ARCH_RISCV
    // The IDF finds no callers on this processor, only the return address.
    line.add(", cause %u at 0x%08x, PC 0x%08x, trace 0x%08x", unsigned(crash.ex_info.mcause), unsigned(crash.ex_info.mtval),
             unsigned(crash.exc_pc), unsigned(crash.ex_info.ra));
#else
    line.add(", cause %u at 0x%08x, PC 0x%08x, trace", unsigned(crash.ex_info.exc_cause), unsigned(crash.ex_info.exc_vaddr),
             unsigned(crash.exc_pc));
    const auto &trace = crash.exc_bt_info;
    for (size_t i = 0; i < std::min<size_t>(trace.depth, std::size(trace.bt)); ++i)
        line.add(" 0x%08x", unsigned(trace.bt[i]));
    if (trace.corrupted)
        line.add(" (broken)");
#endif
}

} // namespace

void describeCrash(char (&text)[crashReportSize])
{
    text[0] = 0;
    // The partition tables of 4 MB have no room for it, and the IDF calls that an error in the log.
    if (!esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr) ||
        esp_core_dump_image_check() != ESP_OK)
        return;
    // More than 1 KB on the ESP32-C3.
    const std::unique_ptr<esp_core_dump_summary_t> crash(new (std::nothrow) esp_core_dump_summary_t{});
    if (!crash || esp_core_dump_get_summary(crash.get()) != ESP_OK)
        return;
    Line line(text);
    line.add("%.*s, build %.*s", int(sizeof(crash->exc_task)), crash->exc_task, int(sizeof(crash->app_elf_sha256)),
             reinterpret_cast<const char *>(crash->app_elf_sha256));
    addTrace(line, *crash);
    char reason[160] = "";
    if (esp_core_dump_get_panic_reason(reason, sizeof(reason)) == ESP_OK && reason[0])
        line.add(", %s", reason);
    for (char *c = text; *c; ++c)
        if (*c < ' ' || *c > '~' || *c == '"' || *c == '\\')
            *c = '?';
}
