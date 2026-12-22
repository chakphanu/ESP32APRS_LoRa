#include "main.h"
#include "config/groups.h"
#include "config_paths.h"
#include "config_persistence.h"
#include "messaging/signed_at.h"
#include <LITTLEFS.h>

#define FORMAT_LITTLEFS_IF_FAILED true
extern fs::LITTLEFSFS LITTLEFS;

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

    const LoadResult file = loadConfiguration(fw::config_paths::primaryFile, config);
    if (file.mustKeep)
    {
        log_e("Factory settings until the next restart, and no saves: the settings file may still be good");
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
