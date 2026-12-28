#pragma once
#include <cstddef>
#include <cstdint>
using esp_err_t = int;
enum { ESP_OK, ESP_FAIL = -1, ESP_ERR_NOT_FOUND = 0x105 };
struct esp_core_dump_summary_t
{
    char exc_task[16];
    uint32_t exc_pc;
    uint8_t app_elf_sha256[10];
#if CONFIG_IDF_TARGET_ARCH_RISCV
    struct { uint8_t stackdump[1024]; uint32_t dump_size; } exc_bt_info;
    struct { uint32_t mcause, mtval, ra; } ex_info;
#else
    struct { uint32_t bt[16]; uint32_t depth; bool corrupted; } exc_bt_info;
    struct { uint32_t exc_cause, exc_vaddr; } ex_info;
#endif
};
esp_err_t esp_core_dump_image_check();
esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t *summary);
esp_err_t esp_core_dump_get_panic_reason(char *text, size_t size);
