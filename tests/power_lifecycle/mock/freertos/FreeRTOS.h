#pragma once
#include <cassert>
#include <mutex>

constexpr int pdPASS = 1, pdTRUE = 1;
#define pdMS_TO_TICKS(n) (n)
constexpr unsigned portTICK_PERIOD_MS = 1;
using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}

inline thread_local bool activityLocked = false;
inline thread_local void (*beforeActivityLock)() = nullptr;
inline thread_local void (*afterActivityLock)() = nullptr;

inline void portENTER_CRITICAL(portMUX_TYPE *mux)
{
    assert(!activityLocked);
    if (beforeActivityLock)
    {
        const auto hook = beforeActivityLock;
        beforeActivityLock = nullptr;
        hook();
    }
    mux->lock();
    activityLocked = true;
}

inline void portEXIT_CRITICAL(portMUX_TYPE *mux)
{
    assert(activityLocked);
    activityLocked = false;
    mux->unlock();
    if (afterActivityLock)
    {
        const auto hook = afterActivityLock;
        afterActivityLock = nullptr;
        hook();
    }
}
