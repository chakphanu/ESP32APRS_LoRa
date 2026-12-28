#include "app/crash_report.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <esp_core_dump.h>
#include <esp_partition.h>
#include <string>

static bool partition = true;
static esp_err_t image = ESP_OK, read = ESP_OK;
static const char *reason = nullptr;
static esp_core_dump_summary_t kept;
static unsigned checks = 0;
const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *)
{
    static const esp_partition_t it;
    assert(type == ESP_PARTITION_TYPE_DATA && subtype == ESP_PARTITION_SUBTYPE_DATA_COREDUMP);
    return partition ? &it : nullptr;
}
esp_err_t esp_core_dump_image_check() { return ++checks, image; }
esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t *summary)
{
    assert(image == ESP_OK); // The IDF reads the image without a check of its own.
    *summary = kept;
    return read;
}
esp_err_t esp_core_dump_get_panic_reason(char *text, size_t size)
{
    if (!reason)
        return ESP_ERR_NOT_FOUND;
    std::snprintf(text, size, "%s", reason);
    return ESP_OK;
}

static std::string report()
{
    char text[crashReportSize];
    std::memset(text, 'x', sizeof(text));
    describeCrash(text);
    assert(std::memchr(text, 0, sizeof(text)));
    return text;
}

int main()
{
    std::strcpy(kept.exc_task, "taskNetwork");
    std::strcpy(reinterpret_cast<char *>(kept.app_elf_sha256), "1a2b3c4d5");
    kept.exc_pc = 0x42001234;
#if CONFIG_IDF_TARGET_ARCH_RISCV
    kept.ex_info = {5, 4, 0x42005678};
    const std::string start = "taskNetwork, build 1a2b3c4d5, cause 5 at 0x00000004, PC 0x42001234, trace 0x42005678";
#else
    kept.ex_info = {28, 4};
    kept.exc_bt_info = {{0x42001234, 0x42005678}, 2, false};
    const std::string start = "taskNetwork, build 1a2b3c4d5, cause 28 at 0x00000004, PC 0x42001234, trace 0x42001234 0x42005678";
#endif
    assert(report() == start);
    reason = "assert failed: x";
    assert(report() == start + ", assert failed: x");

    // Bytes that are no text, as in a task that was overwritten.
    std::memcpy(kept.exc_task, "a\n\xff\"\\b\0", 7);
    assert(report().substr(0, 7) == "a????b,");

#if !CONFIG_IDF_TARGET_ARCH_RISCV
    kept.exc_bt_info.corrupted = true;
    assert(report().find("0x42005678 (broken), ") != std::string::npos);
    kept.exc_bt_info.depth = 4000000000; // Never past the end of the list.
#endif
    // The longest: all of the fields, and no end in the texts.
    std::memset(kept.exc_task, 'T', sizeof(kept.exc_task));
    std::memset(kept.app_elf_sha256, 'f', sizeof(kept.app_elf_sha256));
    const std::string longest(1000, 'r');
    reason = longest.c_str();
    assert(report().size() < crashReportSize && report().substr(0, 17) == std::string(16, 'T') + ",");

    // Nothing kept, or nothing to trust.
    read = ESP_FAIL;
    assert(report().empty());
    read = ESP_OK;
    image = ESP_ERR_NOT_FOUND;
    assert(report().empty());
    partition = false;
    checks = 0;
    assert(report().empty() && !checks); // The IDF writes an error to the log without the partition.
    puts("Crash report passed");
}
