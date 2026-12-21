#pragma once

#include <cassert>
#include <condition_variable>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>

using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}

using BaseType_t = int;
using TickType_t = uint32_t;
using TaskHandle_t = std::thread::id;

constexpr BaseType_t pdTRUE = 1;
constexpr BaseType_t pdFALSE = 0;
constexpr TickType_t portMAX_DELAY = UINT32_MAX;
constexpr TickType_t pdMS_TO_TICKS(unsigned ms) { return ms / 10; }

struct StaticSemaphore_t
{
    std::mutex mutex;
    std::condition_variable changed;
    bool binary = false;
    bool available = false;
    std::thread::id owner{};
    bool finiteWaiting = false;
    bool infiniteWaiting = false;
    bool expire = false;
    bool expired = false;
    bool deferTimeout = false;
    bool deferSignal = false;
    bool signalReceived = false;
};

using SemaphoreHandle_t = StaticSemaphore_t *;

namespace mock {

inline bool failMutex = false;
inline bool failCompletion = false;
inline SemaphoreHandle_t completion = nullptr;
inline SemaphoreHandle_t dataMutex = nullptr;
inline SemaphoreHandle_t secondaryMutex = nullptr;
// Only the GNSS fixture opts into snapshot-lock ownership checks.
inline SemaphoreHandle_t trackedSecondaryMutex = nullptr;
inline thread_local bool ownsDataLock = false;
inline thread_local bool ownsSecondaryLock = false;
inline thread_local unsigned criticalEntries = 0;

inline void waitFor(bool StaticSemaphore_t::*state)
{
    assert(completion);
    std::unique_lock<std::mutex> lock(completion->mutex);
    completion->changed.wait(lock, [&] { return completion->*state; });
}

inline void set(bool StaticSemaphore_t::*state, bool value)
{
    assert(completion);
    std::lock_guard<std::mutex> lock(completion->mutex);
    completion->*state = value;
    completion->changed.notify_all();
}

// Expire a timed wait even if the task is not scheduled to resume yet.
inline void expire(bool deferReturn = false)
{
    assert(completion);
    std::lock_guard<std::mutex> lock(completion->mutex);
    assert(completion->finiteWaiting);
    completion->deferTimeout = deferReturn;
    completion->expire = true;
    completion->changed.notify_all();
}

} // namespace mock

inline void portENTER_CRITICAL(portMUX_TYPE *mux)
{
    mux->lock();
    ++mock::criticalEntries;
}

inline void portEXIT_CRITICAL(portMUX_TYPE *mux)
{
    mux->unlock();
}
