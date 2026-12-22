/*
 Name:		ESP32APRS
 Created:	13-10-2023 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "config.h"
#include "config_paths.h"
#include "json_fields.h"
#include <LITTLEFS.h>
#include "FS.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

extern fs::LITTLEFSFS LITTLEFS;

// Serialize reads, writes and repairs on the same pair of files.
static SemaphoreHandle_t configMutex()
{
    static StaticSemaphore_t storage;
    static SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&storage);
    return mutex;
}

namespace
{
class ConfigStageWriter
{
    File &file;
    uint8_t bytes[256];
    size_t used = 0;
    bool ok = true;

public:
    explicit ConfigStageWriter(File &target) : file(target) {}

    bool drain()
    {
        if (ok && used != 0)
            ok = file.write(bytes, used) == used;
        used = 0;
        return ok;
    }

    size_t write(uint8_t byte)
    {
        if (!ok || (used == sizeof(bytes) && !drain()))
            return 0;
        bytes[used++] = byte;
        return 1;
    }

    size_t write(const uint8_t *src, size_t size)
    {
        size_t copied = 0;
        while (ok && copied < size)
        {
            if (used == sizeof(bytes) && !drain())
                break;
            const size_t count = std::min(sizeof(bytes) - used, size - copied);
            std::memcpy(bytes + used, src + copied, count);
            used += count;
            copied += count;
        }
        return copied;
    }
};
}

// A configuration file is only accepted when it is complete: exact size, an
// opening brace and a closing brace. This catches the truncated / 0 byte files
// that a low-flash or interrupted write used to leave behind.
static bool verifyConfigFile(const char *filename, size_t expectedSize)
{
    File f = LITTLEFS.open(filename, FILE_READ);
    if (!f)
        return false;

    size_t size = f.size();
    if (size == 0 || size != expectedSize)
    {
        f.close();
        return false;
    }

    char first = 0;
    char last = 0;
    f.seek(0);
    bool firstOk = (f.read((uint8_t *)&first, 1) == 1);
    f.seek(size - 1);
    bool lastOk = (f.read((uint8_t *)&last, 1) == 1);
    f.close();

    return firstOk && lastOk && first == '{' && last == '}';
}

// Copies src over dst and verifies the result. last.cfg is kept intact so it
// can still be restored on the next boot if the copy fails.
static bool copyConfigFile(const char *src, const char *dst, size_t expectedSize)
{
    if (strcmp(src, dst) == 0)
        return verifyConfigFile(dst, expectedSize);

    File in = LITTLEFS.open(src, FILE_READ);
    if (!in)
        return false;

    // FILE_WRITE truncates the destination without unlinking it first.
    File out = LITTLEFS.open(dst, FILE_WRITE);
    if (!out)
    {
        in.close();
        return false;
    }

    uint8_t buff[256];
    size_t total = 0;
    bool ok = true;
    while (in.available() > 0)
    {
        size_t len = in.read(buff, sizeof(buff));
        if (len == 0)
        {
            ok = false;
            break;
        }
        if (out.write(buff, len) != len)
        {
            ok = false;
            break;
        }
        total += len;
    }
    in.close();
    out.flush();
    out.close();

    if (!ok || total != expectedSize)
    {
        log_d("Copy %s to %s failed (%u/%u byte)", src, dst, (unsigned int)total, (unsigned int)expectedSize);
        return false;
    }
    return verifyConfigFile(dst, expectedSize);
}

// Saves the configuration to a file
bool saveConfiguration(const char *filename, const Configuration &config)
{
    SemaphoreHandle_t cfg_mutex = configMutex();
    if (xSemaphoreTake(cfg_mutex, portMAX_DELAY) == pdTRUE)
    {
        const char *stage = fw::config_paths::saveStageFile;
        bool saved = false;

        JsonDocument doc;
        fw::settings::toJson(config, doc);

        // A partial document can still serialize as valid, shorter JSON.
        if (doc.overflowed())
        {
            log_d("Not enough memory to save configuration");
            xSemaphoreGive(cfg_mutex);
            return false;
        }

        File file = LITTLEFS.open(stage, FILE_WRITE);
        if (!file)
        {
            log_d("Failed to create file %s", stage);
            xSemaphoreGive(cfg_mutex);
            return false;
        }

        // Serialize JSON to file
        size_t expected = measureJson(doc);
        size_t written;
        bool drained;
        {
            ConfigStageWriter writer(file);
            written = serializeJson(doc, writer);
            drained = writer.drain();
        }
        file.flush();

        // Close the file
        file.close();

        if (!drained)
        {
            log_d("Failed to drain staging buffer to file %s", stage);
        }
        else if (written != expected || !verifyConfigFile(stage, expected))
        {
            log_d("Failed to write to file %s (%u/%u byte)", stage, (unsigned int)written, (unsigned int)expected);
        }
        else if (!LITTLEFS.rename(stage, fw::config_paths::backupFile))
        {
            log_d("Failed to publish %s", stage);
        }
        else if (copyConfigFile(fw::config_paths::backupFile, filename, expected))
        {
            saved = true;
        }
        else
        {
            log_d("Failed to update %s, %s kept for recovery", filename, fw::config_paths::backupFile);
        }

        if (!saved && LITTLEFS.exists(stage))
            LITTLEFS.remove(stage);
        xSemaphoreGive(cfg_mutex);
        return saved;
    }
    return false;
}

FileCheck switchOffMessageCommands(const char *filename, bool &wasOn)
{
    wasOn = false;
    File file = LITTLEFS.open(filename, FILE_READ);
    if (!file)
        return FileCheck::Failed;
    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, file);
    file.close();
    if (error == DeserializationError::NoMemory)
        return FileCheck::Failed;
    if (error || !fw::settings::isSettingsFile(doc))
        return FileCheck::NotSettings;
    if (fw::settings::commandModeOf(doc) == fw::CommandMode::Off)
        return FileCheck::Good;
    fw::settings::switchOffCommands(doc);
    file = LITTLEFS.open(filename, FILE_WRITE);
    if (!file)
        return FileCheck::Failed;
    ConfigStageWriter writer(file);
    serializeJson(doc, writer);
    const bool drained = writer.drain();
    file.flush();
    file.close();
    wasOn = true;
    return drained && verifyConfigFile(filename, measureJson(doc)) ? FileCheck::Good : FileCheck::Failed;
}

// Loads the configuration from a file
static bool loadConfigFile(const char *filename, Configuration &config, size_t &fileSize, bool &converted)
{

    if (!LITTLEFS.exists(filename))
    {
        log_d("File %s not found.", filename);
        return false;
    }

    // Open file for reading
    File f = LITTLEFS.open(filename);
    if (f)
    {
        fileSize = f.size();
        log_d("Loading %s file. Size=%d", filename, fileSize);

        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, f);
        f.close();
        if (error)
        {
            log_d("Failed to read file, using default configuration");
            return false;
        }
        if (!fw::settings::isSettingsFile(doc))
        {
            log_e("%s is no settings file", filename);
            return false;
        }

        converted = fw::settings::fromJson(doc, config);
        return true;
    }
    else
    {
        log_d("Can't load %s file.", filename);
    }
    return false;
}

// Loads the configuration, falling back to the staged copy when the main file
// is missing, empty or corrupt.
bool loadConfiguration(const char *filename, Configuration &config, bool *converted)
{
    SemaphoreHandle_t cfg_mutex = configMutex();
    if (xSemaphoreTake(cfg_mutex, portMAX_DELAY) != pdTRUE)
        return false;

    size_t fileSize = 0;
    bool changed = false;
    bool loaded = loadConfigFile(filename, config, fileSize, changed);
    if (!loaded && strcmp(filename, fw::config_paths::backupFile) != 0)
    {
        log_d("%s unusable, trying %s", filename, fw::config_paths::backupFile);
        loaded = loadConfigFile(fw::config_paths::backupFile, config, fileSize, changed);
        if (loaded)
        {
            // Never reserialize into the only good copy. A failed repair
            // must still return the loaded settings to avoid a factory reset.
            if (!copyConfigFile(fw::config_paths::backupFile, filename, fileSize))
                log_d("Failed to repair %s, using %s", filename, fw::config_paths::backupFile);
        }
    }
    xSemaphoreGive(cfg_mutex);
    if (converted)
        *converted = loaded && changed;
    return loaded;
}
