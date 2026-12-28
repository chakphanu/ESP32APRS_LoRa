#include "storage/log.h"
#include "app/memory_ledger.h"

#include <Arduino.h>
#include "main.h"
#include "config_persistence.h"
#include "log_format.h"
#include "storage/flash_gate.h"
#include "storage/log_store.h"
#include <LITTLEFS.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <unistd.h>
#include <new>

namespace {

using fw::data::ReadStatus;
using fw::position::PositionData;
using fw::sensor::SensorSnapshot;
using fw::storage::LogKind;
using fw::storage::TelemetryColumns;

// The last column plan captured for one log file. Each role owns one; all
// writers run in taskAPRS.
struct TelemetryPlan {
    TelemetryColumns columns;
    uint32_t inputsVersion;
    bool captured;
};

TelemetryPlan trackerPlan{};
TelemetryPlan igatePlan{};
TelemetryPlan digiPlan{};

static_assert(fw::storage::logHeaderCapacity <= fw::storage::logHeaderLimit(LogKind::Weather) &&
                  fw::storage::logRowCapacity <= fw::storage::logLineCapacity,
              "The store must take every formatted line");

// One header and one row, written by taskAPRS only and reused by every log.
struct Workspace {
    char header[fw::storage::logHeaderCapacity];
    char row[fw::storage::logRowCapacity];
};

// Allocated by the first row and kept for the boot, so a board that never logs
// pays nothing. Null when the allocation failed: the row is counted as dropped
// and a later one tries again.
Workspace *workspace()
{
    static Workspace *lines = nullptr;
    if (!lines)
    {
        lines = new (std::nothrow) Workspace;
        fw::memory::noteBlock("Log line buffer", lines, sizeof(Workspace));
    }
    if (!lines)
        fw::storage::logStore().countUnallocated();
    return lines;
}

// LOG_FLASH as last read outside a settings edit.
bool flashSelected()
{
    static bool selected = false;
    const fw::settings::Read read;
    if (read || !fw::settings::editsAvailable())
        selected = (config.log & LOG_FLASH) != 0;
    return selected;
}

// taskAPRS is the sole appender. Trust the last write only on this boot
// and while the file has the expected size. No persistent second owner.
struct LastHeader {
    size_t expectedSize;
    uint32_t hash;
};
LastHeader lastHeaders[fw::storage::logKindCount]{};

// Of the file name and the header, so that a file of another month is another one.
uint32_t hashOf(const char *name, const char *header, size_t length)
{
    uint32_t hash = 2166136261u; // FNV-1a
    const auto add = [&hash](char c) { hash = (hash ^ uint8_t(c)) * 16777619u; };
    for (; *name; ++name)
        add(*name);
    for (size_t i = 0; i < length; ++i)
        add(header[i]);
    return hash;
}

// A monthly file can be large. Compare the last complete header in a
// bounded suffix, byte for byte. A row starts with a year. Any other line
// supersedes the previous header. If uncertain, repeat the header.
bool underHeader(const char *name, size_t size, const char *header, size_t length)
{
    File file = LITTLEFS.open(name, "r");
    if (!file || file.size() != size)
        return false;
    constexpr size_t limit = fw::storage::logHeaderCapacity + 2 * fw::storage::logRowCapacity;
    const size_t start = size > limit ? size - limit : 0;
    if (start && !file.seek(start))
        return false;
    bool lineStart = start == 0; // Ignore the first partial line.
    bool comparing = false;
    bool matched = false;
    size_t compared = 0;
    uint8_t block[128];
    for (size_t at = start; at < size;)
    {
        const size_t count = std::min(sizeof(block), size - at);
        if (file.read(block, count) != count)
            return false;
        for (size_t i = 0; i < count; ++i)
        {
            const char c = static_cast<char>(block[i]);
            if (lineStart)
            {
                comparing = c < '0' || c > '9';
                if (comparing)
                {
                    matched = true;
                    compared = 0;
                }
            }
            if (comparing)
            {
                matched = matched && compared < length && header[compared] == c;
                ++compared;
                if (c == '\n' && compared != length)
                    matched = false;
            }
            lineStart = c == '\n';
        }
        at += count;
    }
    return lineStart && matched;
}

// An interrupted append can leave part of a line, including after a reset.
// Inspect at most the longest line. Never guess a boundary after a read error.
bool recoverLogEnd(const char *name, size_t &length, bool &repaired)
{
    File file = LITTLEFS.open(name, "r");
    if (!file)
        return false;
    const size_t size = file.size();
    constexpr size_t limit = std::max(fw::storage::logHeaderCapacity, fw::storage::logRowCapacity);
    const size_t lower = size > limit ? size - limit : 0;
    uint8_t block[64];
    length = size;
    while (length > lower)
    {
        const size_t count = std::min(sizeof(block), length - lower);
        if (!file.seek(length - count) || file.read(block, count) != count)
            return false;
        size_t i = count;
        while (i && block[i - 1] != '\n')
            --i;
        length -= count - i;
        if (i)
            break;
    }
    if (length == size)
        return true;
    if (length == lower && lower)
        return false;
    file.close();

    // Arduino File has no truncate. LittleFS provides it through its VFS mount.
    const char *mount = LITTLEFS.mountpoint();
    char path[64];
    const int n = mount ? std::snprintf(path, sizeof(path), "%s%s", mount, name) : -1;
    if (n <= 0 || size_t(n) >= sizeof(path) || ::truncate(path, length) != 0)
        return false;
    repaired = true;
    return true;
}

void appendFile(const char *name, LogKind kind, const Workspace &lines, size_t headerLength, size_t rowLength)
{
    size_t before = 0;
    bool repaired = false;
    if (LITTLEFS.exists(name) && !recoverLogEnd(name, before, repaired))
        return;
    LastHeader &last = lastHeaders[size_t(kind)];
    const uint32_t hash = hashOf(name, lines.header, headerLength);
    const bool header = !before || repaired ||
        (last.expectedSize == before ? last.hash != hash : !underHeader(name, before, lines.header, headerLength));
    last = {}; // Recheck the file after an open, write or recovery failure.
    File f = LITTLEFS.open(name, "a");
    if (!f || f.size() != before)
        return;
    const bool ready = !header || f.write(reinterpret_cast<const uint8_t *>(lines.header), headerLength) == headerLength;
    const bool complete = ready && f.write(reinterpret_cast<const uint8_t *>(lines.row), rowLength) == rowLength;
    f.close();

    // Buffered writes can fail only at close. Remember a complete header even
    // if the following row was short; never put a new row after a torn line.
    if (header || !complete)
    {
        size_t end = 0;
        if (!recoverLogEnd(name, end, repaired))
            return;
        if (header && ready && end >= before + headerLength)
            last = {end, hash};
        return;
    }
    // A short buffered write at close changes the size on the next pass.
    last = {before + rowLength, hash};
}

// Without memory for the store the row is dropped there, and the caller goes
// on as usual. The file does not depend on the store.
void keepRow(LogKind kind, const struct tm &time, const Workspace &lines,
             size_t headerLength, size_t rowLength)
{
    const char *name = fw::storage::logName(kind);
    if (!headerLength || !rowLength)
    {
        log_e("Log row for %s does not fit", name);
        return;
    }
    static bool reported = false;
    const auto result = fw::storage::logStore().push(kind, lines.header, headerLength,
                                                     lines.row, rowLength, millis());
    const bool missing = result == fw::storage::LogStore::Result::NoMemory;
    if (missing && !reported)
        log_e("No memory for the RAM log");
    reported = missing;

    if (!flashSelected())
        return;
    // A format frees the file descriptors: the row then stays in RAM only.
    const fw::storage::FlashUse flash;
    if (!flash)
        return;
    char fileName[32];
    if (fw::storage::formatFileName(fileName, sizeof(fileName), name, time))
        appendFile(fileName, kind, lines, headerLength, rowLength);
}

void logTelemetry(TelemetryPlan &plan, LogKind kind,
                  const uint8_t (&channels)[5], const bool (&averages)[5],
                  const char (&parameters)[5][10],
                  const PositionData &row)
{
    {
        // While the settings are being edited the row is still written with
        // the last captured plan. Only a log that never captured one skips it.
        const fw::settings::Read read;
        if (read || !fw::settings::editsAvailable())
        {
            auto &columns = plan.columns;
            std::memcpy(columns.channels, channels, sizeof(columns.channels));
            std::memcpy(columns.averages, averages, sizeof(columns.averages));
            std::memcpy(columns.parameters, parameters, sizeof(columns.parameters));
            std::memset(columns.units, 0, sizeof(columns.units));
            for (unsigned i = 0; i < 5; ++i)
                if (channels[i] > 0 && channels[i] <= SENSOR_NUMBER)
                    std::memcpy(columns.units[i], config.sensor[channels[i] - 1].unit, sizeof(columns.units[i]));
            columns.thousandths = fw::sensor::thousandthRows(config.sensor);
            plan.inputsVersion = fw::sensor::requestedInputsVersion();
            plan.captured = true;
        }
    }
    if (!plan.captured)
        return;
    const TelemetryColumns &columns = plan.columns;

    SensorSnapshot snapshot;
    const bool available = fw::sensor::copyCurrent(snapshot, plan.inputsVersion) == ReadStatus::Ok;
    struct tm tmstruct;
    getLocalTime(&tmstruct, 100);

    Workspace *lines = workspace();
    if (!lines)
        return;
    const size_t headerLength =
        fw::storage::formatTelemetryHeader(lines->header, sizeof(lines->header), columns);
    const size_t rowLength = fw::storage::formatTelemetryRow(
        lines->row, sizeof(lines->row), {tmstruct, row}, columns,
        available ? &snapshot.value : nullptr);
    keepRow(kind, tmstruct, *lines, headerLength, rowLength);
}

} // namespace

void logTracker(const fw::position::PositionData &row)
{
    logTelemetry(trackerPlan, LogKind::Tracker, config.trk_tlm_sensor, config.trk_tlm_avg,
                 config.trk_tlm_PARM, row);
}

void logIGate(const fw::position::PositionData &row)
{
    logTelemetry(igatePlan, LogKind::IGate, config.igate_tlm_sensor, config.igate_tlm_avg,
                 config.igate_tlm_PARM, row);
}

void logDigi(const fw::position::PositionData &row)
{
    logTelemetry(digiPlan, LogKind::Digi, config.digi_tlm_sensor, config.digi_tlm_avg,
                 config.digi_tlm_PARM, row);
}

void logWeather(const fw::storage::WeatherLog &report)
{
    struct tm tmstruct;
    getLocalTime(&tmstruct, 100);

    Workspace *lines = workspace();
    if (!lines)
        return;
    const size_t headerLength =
        fw::storage::formatWeatherHeader(lines->header, sizeof(lines->header), report);
    const size_t rowLength = fw::storage::formatWeatherRow(
        lines->row, sizeof(lines->row), {tmstruct, report.station}, report);
    keepRow(LogKind::Weather, tmstruct, *lines, headerLength, rowLength);
}
