#pragma once
#include <cassert>
#include <mutex>

inline thread_local bool lockHeld = false;
namespace fw {
struct TaskMutex
{
    std::mutex mutex;
    void lock() { assert(!lockHeld); mutex.lock(); lockHeld = true; }
    void unlock() { lockHeld = false; mutex.unlock(); }
};
} // namespace fw
