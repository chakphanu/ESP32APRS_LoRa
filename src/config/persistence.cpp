#include "config_persistence.h"
#include "core/features.h"

#include "config.h"
#include "config/standby_delay.h"
#include "config/serial_settings.h"
#include "config_paths.h"
#include "save_slot.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace fw::settings {
namespace {

using Slot = SaveSlot<Configuration>;
static_assert(std::is_trivially_destructible<Configuration>::value,
              "Stored copies are released without calling a destructor");

StaticSemaphore_t dataMutexStorage;
StaticSemaphore_t completionStorage;
SemaphoreHandle_t dataMutex = nullptr;
SemaphoreHandle_t completion = nullptr;
TaskHandle_t receiver{};
Slot *slot = nullptr;
// Written only under dataMutex. Every target loads 32 bits without a lock.
std::atomic<uint32_t> editGeneration{0};

std::atomic<bool> locked{false};
// Tells whether the live settings are the ones that a restart loads. Bytes that
// no field uses count too, so it can only err to the safe side. Used under
// dataMutex.
uint64_t savedMark = 0;
// The live settings were converted from an older file and wait for their only
// save. Used under dataMutex.
bool conversionOwed = false;
// The settings file could not be loaded but may be good. Set before other tasks run.
bool keepsFile = false;

uint64_t markOf(const Configuration &settings)
{
    const auto *const bytes = reinterpret_cast<const uint8_t *>(&settings);
    uint64_t mark = 0xcbf29ce484222325; // FNV-1a
    for (size_t i = 0; i < sizeof(settings); ++i)
        mark = (mark ^ bytes[i]) * 0x100000001b3;
    return mark;
}

enum class Writer : uint8_t { Idle, Writing, Stopped };
std::atomic<Writer> writer{Writer::Idle};

// By Copy. In heap, because they are seldom needed.
using Stored = std::unique_ptr<Configuration, decltype(&std::free)>;
Stored copies[] = {{nullptr, std::free}, {nullptr, std::free}, {nullptr, std::free}};
static_assert(sizeof(copies) / sizeof(copies[0]) == static_cast<size_t>(Copy::Trial) + 1);
Stored &stored(Copy copy) { return copies[static_cast<size_t>(copy)]; }

constexpr unsigned queueTimeoutMs = 1500;

void *allocateStorage(size_t alignment, size_t size)
{
    void *storage = nullptr;
    if (fw::feature::psram)
        storage = heap_caps_aligned_alloc(alignment, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!storage)
        storage = heap_caps_aligned_alloc(alignment, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return storage;
}

// Hold the slot, but not the data mutex, while reading and repairing the file.
class ReloadDraft
{
public:
    ReloadDraft()
    {
        const Read guard(Read::Mode::Wait);
        if (guard && !locked)
        {
            candidate = slot->beginReload(config);
            generation = editGeneration;
        }
    }

    ~ReloadDraft()
    {
        if (candidate)
        {
            const Read guard(Read::Mode::Wait);
            if (!guard || !slot->endReload())
                std::abort();
        }
    }

    ReloadDraft(const ReloadDraft &) = delete;
    ReloadDraft &operator=(const ReloadDraft &) = delete;

    Configuration *candidate = nullptr;
    uint32_t generation = 0;
};

void writeClaimed(Slot::Ticket ticket, const Configuration &snapshot, bool notifyRequester)
{
    Writer idle = Writer::Idle;
    const bool allowed = writer.compare_exchange_strong(idle, Writer::Writing);
    const bool saved = allowed && saveConfiguration(config_paths::primaryFile, snapshot);
    if (allowed)
        writer = Writer::Idle;
    const uint64_t mark = markOf(snapshot);
    Edit lock;
    if (!lock || !slot->complete(ticket, saved))
        std::abort();
    conversionOwed = false; // Tried once, so a full flash does not see a save in every loop.
    // Nobody knows what a failed save has left behind.
    savedMark = saved ? mark : ~mark;
    if (notifyRequester && xSemaphoreGive(completion) != pdTRUE)
        std::abort();
}

} // namespace

bool initialize(Start start)
{
    if (dataMutex)
        return slot != nullptr;

    dataMutex = xSemaphoreCreateMutexStatic(&dataMutexStorage);
    if (!dataMutex)
        return false;

    receiver = xTaskGetCurrentTaskHandle();
    completion = xSemaphoreCreateBinaryStatic(&completionStorage);
    if (!completion || receiver == TaskHandle_t{})
        return false;

    void *storage = allocateStorage(alignof(Slot), sizeof(Slot));
    if (!storage)
        return false;

    slot = new (storage) Slot;
    savedMark = markOf(config); // Just loaded, before any other task runs.
    if (start != Start::Saved)
        savedMark = ~savedMark;
    conversionOwed = start == Start::Converted;
    keepsFile = start == Start::KeepFile;
    return true;
}

void dropOwedSave()
{
    const Edit lock(true);
    if (lock)
        conversionOwed = false;
}

bool editsAvailable()
{
    return dataMutex != nullptr;
}

uint32_t generation()
{
    return editGeneration;
}

Edit::Edit() : Edit(true)
{
    if (locked_)
    {
        ++editGeneration;
        publishesSettings_ = true;
        initialStandbySeconds_ = config.pwr_stanby_delay;
    }
}

Edit::Edit(bool wait)
    : locked_(dataMutex && xSemaphoreTake(dataMutex, wait ? portMAX_DELAY : 0) == pdTRUE)
{
}

Edit::~Edit()
{
    unlock();
}

void Edit::unlock()
{
    if (locked_)
    {
        if (publishesSettings_)
        {
            if (config.pwr_stanby_delay != initialStandbySeconds_)
                publishStandbyDelay(config.pwr_stanby_delay);
            publishSerialSettings();
        }
        if (xSemaphoreGive(dataMutex) != pdTRUE)
            std::abort();
        locked_ = false;
    }
}

bool Edit::save()
{
    if (!locked)
        return write(false);
    unlock();
    return false;
}

bool Edit::write(bool trial)
{
    if (!locked_)
        return false;

    const Slot::Ticket ticket = slot && !keepsFile ? slot->submit(trial ? *stored(Copy::Trial) : config) : 0;
    if (!ticket)
    {
        unlock();
        return false;
    }

    if (xTaskGetCurrentTaskHandle() == receiver)
    {
        // Claim under the existing lock so the loop can always finish its
        // own request without waiting for a later service opportunity.
        Slot::Ticket claimed;
        const Configuration *snapshot = slot->claim(claimed);
        if (!snapshot || claimed != ticket)
            std::abort();
        unlock();
        writeClaimed(ticket, *snapshot, false);
    }
    else
    {
        unlock();
        if (xSemaphoreTake(completion, pdMS_TO_TICKS(queueTimeoutMs)) != pdTRUE)
        {
            {
                Edit lock(true);
                if (!lock)
                    std::abort();
                if (slot->cancel(ticket))
                    return false;
            }
            // An accepted write must finish. A concurrent completion still
            // owns its signal until this requester consumes it.
            if (xSemaphoreTake(completion, portMAX_DELAY) != pdTRUE)
                std::abort();
        }
    }

    Edit lock(true);
    bool saved = false;
    // Keep the slot occupied until the requester can receive its own result.
    if (!lock || !slot->collect(ticket, saved))
        std::abort();
    return saved;
}

bool save()
{
    Edit edit(true);
    return edit.save();
}

ReloadResult reload()
{
    if (!slot)
        return ReloadResult::Failed;

    const ReloadDraft draft;
    if (!draft.candidate)
        return ReloadResult::Busy;

    // Start with the current values because the file can omit fields.
    const LoadResult file = loadConfiguration(config_paths::primaryFile, *draft.candidate);
    if (file.mustKeep)
    {
        // Keep the live settings. A pending conversion could overwrite a newer
        // primary after the reload slot is released.
        dropOwedSave();
        return ReloadResult::Failed;
    }
    if (!file)
        return ReloadResult::Failed;

    {
        Edit lock(true);
        if (!lock)
            return ReloadResult::Failed;
        if (editGeneration != draft.generation)
            return ReloadResult::Busy;
        const bool standbyChanged = config.pwr_stanby_delay != draft.candidate->pwr_stanby_delay;
        config = *draft.candidate;
        if (standbyChanged)
            publishStandbyDelay(config.pwr_stanby_delay);
        publishSerialSettings();
        savedMark = markOf(config);
        if (file.converted)
            savedMark = ~savedMark;
        conversionOwed = file.converted;
        loweredDrives = file.lowered;
        ++editGeneration;
    }
    return ReloadResult::Loaded;
}

void service()
{
    if (!slot || xTaskGetCurrentTaskHandle() != receiver)
        return;

    Slot::Ticket ticket;
    const Configuration *snapshot;
    {
        Edit lock(false);
        if (!lock)
            return;
        snapshot = slot->claim(ticket);
        if (!snapshot && conversionOwed)
            lock.write(false); // Refused during a pause, and then owed until the next call.
    }
    if (!snapshot)
        return;

    writeClaimed(ticket, *snapshot, true);
}

bool pauseIfIdle()
{
    if (!slot)
        return true;
    Edit lock(true);
    return lock && slot->pauseIfIdle();
}

bool resume()
{
    if (!slot)
        return true;
    Edit lock(true);
    return lock && slot->resume();
}

bool lockIfSaved()
{
    Edit lock(true);
    // A pause is possible only when no save is on its way.
    if (!lock || !slot || !slot->pauseIfIdle())
        return false;
    slot->resume();
    if (keepsFile || markOf(config) != savedMark)
        return false;
    locked = true;
    return true;
}

bool savesLocked()
{
    return locked;
}

void unlockSaves()
{
    dropCopy(Copy::Old);
    dropCopy(Copy::Trial);
    locked = false;
}

bool settingsUntouched()
{
    Edit lock(true);
    return lock && markOf(config) == savedMark;
}

bool copySettings(Copy to)
{
    Stored &copy = stored(to);
    if (!copy)
    {
        void *const storage = allocateStorage(alignof(Configuration), sizeof(Configuration));
        if (!storage)
            return false;
        copy.reset(new (storage) Configuration);
    }
    Edit lock(true);
    if (lock)
        *copy = config;
    return static_cast<bool>(lock);
}

void moveCopy(Copy from, Copy to) { stored(to) = std::move(stored(from)); }
void dropCopy(Copy copy) { stored(copy).reset(); }

void restoreSettings(Copy from)
{
    Edit edit;
    if (edit && stored(from))
        config = *stored(from);
}

bool keepOrRestore(Copy before, bool (*good)(const Configuration &before, const Configuration &now, void *context), void *context)
{
    Edit edit;
    if (!edit)
        return false;
    if (!stored(before) || good(*stored(before), config, context))
        return true;
    config = *stored(before);
    return false;
}

bool saveAndUnlock()
{
    Edit edit(true);
    if (!stored(Copy::Trial) || !edit.write(true))
        return false;
    unlockSaves();
    return true;
}

bool stopWrites()
{
    Writer idle = Writer::Idle;
    return writer.compare_exchange_strong(idle, Writer::Stopped) || idle == Writer::Stopped;
}

void pauseForShutdown()
{
    while (!pauseIfIdle())
    {
        service();
        vTaskDelay(1);
    }
}

} // namespace fw::settings
