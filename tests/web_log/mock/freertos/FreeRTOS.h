#pragma once
#include <mutex>
using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(mux) (mux)->lock()
// A test can run something right after a lock is given back, once.
inline void (*afterUnlock)() = nullptr;
inline void mockExit(portMUX_TYPE *mux)
{
    mux->unlock();
    if (void (*const run)() = afterUnlock)
    {
        afterUnlock = nullptr;
        run();
    }
}
#define portEXIT_CRITICAL(mux) mockExit(mux)
inline bool xPortInIsrContext() { return false; }
