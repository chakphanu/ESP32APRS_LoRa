#pragma once

#include "FreeRTOS.h"

inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    if (mock::failMutex)
        return nullptr;
    storage->available = true;
    if (!mock::dataMutex)
        mock::dataMutex = storage;
    else
        mock::secondaryMutex = storage;
    return storage;
}

inline SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t *storage)
{
    if (mock::failCompletion)
        return nullptr;
    storage->binary = true;
    mock::completion = storage;
    return storage;
}

inline BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout)
{
    assert(semaphore);
    std::unique_lock<std::mutex> lock(semaphore->mutex);
    if (!semaphore->binary)
    {
        assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
        if (timeout == 0 && !semaphore->available)
            return pdFALSE;
        // Data locks use a try, a short bounded wait (publish: 1 tick, GNSS
        // consumers: 2 ticks) or an unbounded wait. Anything else is a bug.
        assert(timeout <= 2 || timeout == portMAX_DELAY);
        if (!semaphore->available && timeout != portMAX_DELAY)
        {
            if (!semaphore->changed.wait_for(lock, std::chrono::milliseconds(10 * timeout),
                                               [&] { return semaphore->available; }))
                return pdFALSE;
        }
        else if (!semaphore->available)
        {
            semaphore->infiniteWaiting = true;
            semaphore->changed.notify_all();
            semaphore->changed.wait(lock, [&] { return semaphore->available; });
            semaphore->infiniteWaiting = false;
        }
        semaphore->available = false;
        semaphore->owner = std::this_thread::get_id();
        mock::ownsDataLock = semaphore == mock::dataMutex;
        mock::ownsSecondaryLock = semaphore == mock::trackedSecondaryMutex;
        return pdTRUE;
    }

    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    if (!semaphore->available)
    {
        if (timeout == 0)
            return pdFALSE;
        if (timeout == portMAX_DELAY)
        {
            semaphore->infiniteWaiting = true;
            semaphore->changed.notify_all();
            semaphore->changed.wait(lock, [&] { return semaphore->available; });
            semaphore->infiniteWaiting = false;
        }
        else
        {
            assert(timeout == pdMS_TO_TICKS(1500));
            semaphore->finiteWaiting = true;
            semaphore->changed.notify_all();
            semaphore->changed.wait(lock, [&] { return semaphore->available || semaphore->expire; });
            semaphore->finiteWaiting = false;
            if (semaphore->expire)
            {
                semaphore->expire = false;
                semaphore->expired = true;
                semaphore->changed.notify_all();
                semaphore->changed.wait(lock, [&] { return !semaphore->deferTimeout; });
                semaphore->expired = false;
                return pdFALSE;
            }
        }
    }

    semaphore->available = false;
    semaphore->signalReceived = true;
    semaphore->changed.notify_all();
    semaphore->changed.wait(lock, [&] { return !semaphore->deferSignal; });
    semaphore->signalReceived = false;
    return pdTRUE;
}

inline BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    assert(semaphore);
    std::lock_guard<std::mutex> lock(semaphore->mutex);
    if (!semaphore->binary)
    {
        assert(semaphore->owner == std::this_thread::get_id());
        semaphore->owner = {};
        if (semaphore == mock::dataMutex)
        {
            assert(mock::ownsDataLock);
            mock::ownsDataLock = false;
        }
        else if (semaphore == mock::trackedSecondaryMutex)
        {
            assert(mock::ownsSecondaryLock);
            mock::ownsSecondaryLock = false;
        }
    }
    if (semaphore->available)
        return pdFALSE;
    semaphore->available = true;
    semaphore->changed.notify_all();
    return pdTRUE;
}
