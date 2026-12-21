#pragma once

#include <atomic>
#include <mutex>

using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}

inline std::atomic<unsigned> mockCriticalEntries{0};

inline void portENTER_CRITICAL(portMUX_TYPE *mux)
{
    mux->lock();
    ++mockCriticalEntries;
}

inline void portEXIT_CRITICAL(portMUX_TYPE *mux)
{
    mux->unlock();
}
