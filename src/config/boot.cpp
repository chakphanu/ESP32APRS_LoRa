#include "main.h"
#include "config/groups.h"
#include "config_paths.h"
#include "config_persistence.h"
#include "messaging/signed_at.h"
#include "settings/pins.h"
#include <LITTLEFS.h>
#ifdef CONFIG_IDF_TARGET_ESP32S3
#include <esp_psram.h>
#else
#include <esp_private/esp_gpio_reserve.h>
#endif

#define FORMAT_LITTLEFS_IF_FAILED true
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

void loadBootConfiguration()
{
    // Set up serial port
    // #ifdef CORE_DEBUG_LEVEL
    // Serial.begin(115200); // debug
    // #else
    // Serial.begin(9600);   // monitor
    //  #endif

    if (!LITTLEFS.begin(FORMAT_LITTLEFS_IF_FAILED))
    {
        log_d("LITTLEFS Mount Failed");
        // return;
    }
    else
    {
        log_d("File system mounted");
        log_d("Total space: %lu\n", LITTLEFS.totalBytes());
        log_d("Use space:  %lu\n\n", LITTLEFS.usedBytes());
    }

    fw::settings::foundMemoryPins = findMemoryPins(); // The load looks at the pins.
    const LoadResult file = loadConfiguration(fw::config_paths::primaryFile, config);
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
