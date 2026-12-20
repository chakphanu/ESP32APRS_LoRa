#include "config_persistence.h"

#include "config.h"
#include "save_slot.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <cstdlib>
#include <new>

namespace fw::settings {
namespace {

using Slot = SaveSlot<Configuration>;

StaticSemaphore_t dataMutexStorage;
StaticSemaphore_t completionStorage;
SemaphoreHandle_t dataMutex = nullptr;
SemaphoreHandle_t completion = nullptr;
TaskHandle_t receiver{};
Slot *slot = nullptr;

constexpr unsigned queueTimeoutMs = 1500;

void writeClaimed(Slot::Ticket ticket, const Configuration &snapshot, bool notifyRequester)
{
    const bool saved = saveConfiguration("/default.cfg", snapshot);
    Edit lock;
    if (!lock || !slot->complete(ticket, saved))
        std::abort();
    if (notifyRequester && xSemaphoreGive(completion) != pdTRUE)
        std::abort();
}

} // namespace

bool initialize()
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

    void *storage = nullptr;
#ifdef BOARD_HAS_PSRAM
    storage = heap_caps_aligned_alloc(alignof(Slot), sizeof(Slot), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
    if (!storage)
        storage = heap_caps_aligned_alloc(alignof(Slot), sizeof(Slot), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!storage)
        return false;

    slot = new (storage) Slot;
    return true;
}

Edit::Edit() : Edit(true)
{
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
        if (xSemaphoreGive(dataMutex) != pdTRUE)
            std::abort();
        locked_ = false;
    }
}

bool Edit::save()
{
    if (!locked_)
        return false;

    const Slot::Ticket ticket = slot ? slot->submit(config) : 0;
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
                Edit lock;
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

    Edit lock;
    bool saved = false;
    // Keep the slot occupied until the requester can receive its own result.
    if (!lock || !slot->collect(ticket, saved))
        std::abort();
    return saved;
}

bool save()
{
    Edit edit;
    return edit.save();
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
    }
    if (!snapshot)
        return;

    writeClaimed(ticket, *snapshot, true);
}

bool pauseIfIdle()
{
    if (!slot)
        return true;
    Edit lock;
    return lock && slot->pauseIfIdle();
}

bool resume()
{
    if (!slot)
        return true;
    Edit lock;
    return lock && slot->resume();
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
