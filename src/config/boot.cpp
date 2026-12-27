#include "main.h"
#include "config/groups.h"
#include "config_paths.h"
#include "config_persistence.h"
#include "messaging/signed_at.h"
#include "settings/pins.h"
#include <LITTLEFS.h>
#include <esp_partition.h>
#include <algorithm>
#ifdef CONFIG_IDF_TARGET_ESP32S3
#include <esp_psram.h>
#else
#include <esp_private/esp_gpio_reserve.h>
#endif

extern fs::LITTLEFSFS LITTLEFS;

// Which of the pins that only some chips need for the memory this one does.
static uint64_t findMemoryPins()
{
    using fw::settings::maybeMemoryPins;
#ifdef CONFIG_IDF_TARGET_ESP32S3
    return esp_psram_is_initialized() ? maybeMemoryPins : 0;
#else
    // The startup reserves the pins of the flash, which the eFuses of the chip name.
    uint64_t found = 0;
    for (int pin = 0; pin <= fw::settings::lastPin; ++pin)
        if (const uint64_t mask = maybeMemoryPins & uint64_t{1} << pin)
            found |= esp_gpio_is_reserved(mask) ? mask : 0;
    return found;
#endif
}

// A failed mount is not evidence of a new device. Only allow automatic
// formatting after every byte of the intended partition was read as erased.
static bool mountSettings()
{
    // The VFS keeps the address of the base path as long as the mount lasts.
    static constexpr char label[] = "spiffs";
    static constexpr char mount[] = "/littlefs";
    if (LITTLEFS.begin(false, mount, 10, label))
        return true;
    const auto *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                     ESP_PARTITION_SUBTYPE_DATA_SPIFFS, label);
    if (!partition || !partition->size)
        return false;
    uint8_t block[512];
    for (size_t at = 0; at < partition->size; at += sizeof(block))
    {
        const size_t count = std::min<size_t>(sizeof(block), partition->size - at);
        if (esp_partition_read_raw(partition, at, block, count) != ESP_OK ||
            !std::all_of(block, block + count, [](uint8_t byte) { return byte == 0xff; }))
            return false;
    }
    return LITTLEFS.begin(true, mount, 10, label);
}

void loadBootConfiguration()
{
    const bool mounted = mountSettings();
    if (mounted)
    {
        log_d("File system mounted");
        log_d("Total space: %lu\n", LITTLEFS.totalBytes());
        log_d("Use space:  %lu\n\n", LITTLEFS.usedBytes());
    }

    fw::settings::foundMemoryPins = findMemoryPins(); // The load looks at the pins.
    LoadResult file;
    if (mounted)
        file = loadConfiguration(fw::config_paths::primaryFile, config);
    else
    {
        log_e("LittleFS unavailable, using temporary defaults");
        file.mustKeep = true;
    }
    fw::settings::loweredDrives = file.lowered;
    if (file.mustKeep)
    {
        log_e("No saves until the next restart: the settings file may still be good");
        if (!file)
            defaultConfig(config);
    }
    else if (!file)
    {
        log_d("Factory Default");
        defaultConfig(config);
        // Also after a format of the file system.
        if (!fw::signed_at::forgetKey())
            log_e("The key of the signed commands is still stored");
        saveConfiguration(fw::config_paths::primaryFile, config);
    }
#if CORE_DEBUG_LEVEL >= 2
    // Only a report: a device that works with such a value must go on.
    fw::settings::checkSettings(config, [](const fw::settings::Refused &refused) {
        log_w("Setting %s/%u %s: %s", refused.in.key, refused.row + 1, refused.field.key, fw::settings::issueName(refused.issue));
    });
#endif
    using fw::settings::Start;
    if (!fw::settings::initialize(file.mustKeep ? Start::KeepFile : file.converted ? Start::Converted : Start::Saved))
        log_e("Configuration persistence unavailable");
}
