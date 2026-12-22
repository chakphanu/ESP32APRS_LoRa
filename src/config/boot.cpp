#include "main.h"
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

    bool converted = false;
    if (!loadConfiguration(fw::config_paths::primaryFile, config, &converted))
    {
        log_d("Factory Default");
        defaultConfig();
        // Also after a format of the file system.
        if (!fw::signed_at::forgetKey())
            log_e("The key of the signed commands is still stored");
        saveConfiguration(fw::config_paths::primaryFile, config);
    }
    if (!fw::settings::initialize(converted))
        log_e("Configuration persistence unavailable");
}
