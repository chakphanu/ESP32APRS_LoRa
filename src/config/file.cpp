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
// that a low-flash or interrupted write used to leave behind. Any size will do
// without an expected one.
static bool verifyConfigFile(const char *filename, size_t expectedSize = 0)
{
    File f = LITTLEFS.open(filename, FILE_READ);
    if (!f)
        return false;

    size_t size = f.size();
    if (size == 0 || (expectedSize && size != expectedSize))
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

// The file system writes at the close, which reports no error and then leaves the old
// content. That can have the same size.
static bool sameFiles(const char *one, const char *other)
{
    File a = LITTLEFS.open(one, FILE_READ);
    File b = LITTLEFS.open(other, FILE_READ);
    bool same = a && b && a.size() == b.size();
    uint8_t left[128], right[sizeof(left)];
    while (same && a.available() > 0)
    {
        const size_t length = a.read(left, sizeof(left));
        same = length != 0 && b.read(right, length) == length && memcmp(left, right, length) == 0;
    }
    if (a)
        a.close();
    if (b)
        b.close();
    return same;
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
    return sameFiles(src, dst);
}

namespace
{
enum class FileState : uint8_t { Loaded, Missing, Damaged, NoMemory, Unreadable };

// ArduinoJson sees both EOF and a read failure as -1. Record the first
// premature EOF at the point of the read, even if a later read would work.
struct SettingsReader {
    File &file;
    size_t remaining;
    bool failed = false;

    int read()
    {
        const int byte = file.read();
        if (byte < 0)
            failed = failed || remaining != 0;
        else if (remaining)
            --remaining;
        else
            failed = true;
        return byte;
    }
};

FileState readSettings(const char *filename, JsonDocument &doc, size_t &fileSize,
                       const JsonDocument *filter = nullptr)
{
    fileSize = 0;
    File f = LITTLEFS.open(filename);
    if (!f)
    {
        // exists() also needs a file descriptor. Its failure is ambiguous.
        if (LITTLEFS.confirmedMissing(filename))
            return FileState::Missing;
        log_e("Can't open %s", filename);
        return FileState::Unreadable;
    }
    fileSize = f.size();
    log_d("Loading %s file. Size=%d", filename, fileSize);
    SettingsReader input{f, fileSize};
    const DeserializationError error = filter
        ? deserializeJson(doc, input, DeserializationOption::Filter(*filter))
        : deserializeJson(doc, input);
    f.close();
    if (error == DeserializationError::NoMemory)
    {
        log_e("No memory to load %s", filename);
        return FileState::NoMemory;
    }
    if (input.failed)
    {
        log_e("Can't read %s", filename);
        return FileState::Unreadable;
    }
    if (error || !fw::settings::isSettingsFile(doc))
    {
        log_e("%s is no settings file", filename);
        return FileState::Damaged;
    }
    return FileState::Loaded;
}
} // namespace

// Takes over from the old file, or from its copy, what this build does not have, so that a
// firmware that has it again finds it. Do not replace either copy if neither can be read.
static bool keepAbsentKeys(const char *filename, JsonDocument &doc)
{
    JsonDocument filter;
    if (!fw::settings::markAbsentKeys(filter))
        return !filter.overflowed();
    for (const char *key : fw::settings::settingsFileKeys)
        filter[key] = true;
    if (filter.overflowed())
        return false;
    for (const char *name : {filename, fw::config_paths::backupFile})
    {
        JsonDocument kept;
        size_t size;
        const FileState state = readSettings(name, kept, size, &filter);
        // A backup can predate an upload. Never roll back omitted fields
        // merely because the primary could not be read this time.
        if (state == FileState::Unreadable || state == FileState::NoMemory)
            return false;
        if (state != FileState::Loaded)
            continue;
        // These fields identify the file but belong to the live settings.
        for (const char *key : fw::settings::settingsFileKeys)
            kept.remove(key);
        for (const JsonPairConst pair : kept.as<JsonObjectConst>())
            doc[pair.key()] = pair.value();
        return true;
    }
    return false;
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
        const bool complete = !config.keep_absent_keys || keepAbsentKeys(filename, doc);

        // A partial document can still serialize as valid, shorter JSON.
        if (!complete || doc.overflowed())
        {
            log_d("Could not assemble the complete configuration");
            xSemaphoreGive(cfg_mutex);
            return false;
        }

        // One that a power cut has left could pass for the new one.
        if (LITTLEFS.exists(stage))
            LITTLEFS.remove(stage);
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
            // Only report success when boot will choose the verified backup.
            // Reuse the staging document. An I/O failure proves nothing about
            // the contents of an older primary, even if it could not be removed.
            if (strcmp(filename, fw::config_paths::backupFile) != 0)
            {
                saved = LITTLEFS.remove(filename);
                if (!saved)
                {
                    size_t size = 0;
                    const FileState state = readSettings(filename, doc, size);
                    saved = state == FileState::Missing || state == FileState::Damaged;
                }
            }
            log_e("Failed to update %s, the settings are in %s", filename, fw::config_paths::backupFile);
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

namespace
{
FileState loadConfigFile(const char *filename, Configuration &config, size_t &fileSize, LoadResult &result)
{
    JsonDocument doc;
    const FileState state = readSettings(filename, doc, fileSize);
    if (state == FileState::Loaded)
        result.converted = fw::settings::fromJson(doc, config, &result.lowered);
    return state;
}
} // namespace

LoadResult loadConfiguration(const char *filename, Configuration &config)
{
    using fw::config_paths::backupFile;
    LoadResult result;
    SemaphoreHandle_t cfg_mutex = configMutex();
    if (xSemaphoreTake(cfg_mutex, portMAX_DELAY) != pdTRUE)
    {
        result.mustKeep = true;
        return result;
    }

    size_t size = 0, backupSize = 0;
    FileState state = loadConfigFile(filename, config, size, result);
    bool unreadable = state == FileState::Unreadable;
    // Without memory for this file, an older copy would not be the right answer.
    if (state != FileState::Loaded && state != FileState::NoMemory && strcmp(filename, backupFile) != 0)
    {
        log_d("%s unusable, trying %s", filename, backupFile);
        state = loadConfigFile(backupFile, config, backupSize, result);
        unreadable = unreadable || state == FileState::Unreadable;
        // A transient read failure does not prove that the primary is damaged.
        // A backup may predate an upload, so only repair a missing or damaged file.
        if (state == FileState::Loaded && !unreadable)
        {
            // Never reserialize into the only good copy. A failed repair
            // must still return the loaded settings to avoid a factory reset.
            if (!copyConfigFile(backupFile, filename, backupSize))
                log_d("Failed to repair %s, using %s", filename, backupFile);
        }
        else if (!unreadable && state != FileState::NoMemory && (size || backupSize))
        {
            const char *const kept = size >= backupSize ? filename : backupFile;
            if (LITTLEFS.rename(kept, fw::config_paths::brokenFile))
                log_e("%s is now %s", kept, fw::config_paths::brokenFile);
        }
    }
    xSemaphoreGive(cfg_mutex);
    result.loaded = state == FileState::Loaded;
    result.mustKeep = unreadable || state == FileState::NoMemory;
    return result;
}
