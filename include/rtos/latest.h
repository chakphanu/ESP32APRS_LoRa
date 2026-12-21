#pragma once

#include "core/snapshot.h"
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace fw::data {

// One logical writer, multiple task-context readers. Initialize at boot before
// starting the tasks. The owner keeps the store and mutex for the boot lifetime.
template <class T>
class Latest {
public:
    Latest() = default;
    Latest(const Latest &) = delete;
    Latest &operator=(const Latest &) = delete;

    bool initialize()
    {
        if (!mutex_)
            mutex_ = xSemaphoreCreateMutexStatic(&storage_);
        return mutex_ != nullptr;
    }

    // Withdraw the current publication without waiting on a reader. A reader
    // that already has the mutex may finish its private copy of the old value.
    void invalidate() { available_.store(false, std::memory_order_release); }

    bool publish(const T &value, uint32_t now)
    {
        return publishWith(now, [&value](T &out, uint32_t) { out = value; });
    }

    // The adapter may project several completed rows in one commit. The
    // projection only copies values. No nested lock, I/O or escaping reference.
    template <class Fill>
    bool publishWith(uint32_t now, Fill fill)
    {
        const Guard lock(mutex_, 1);
        if (!lock)
            return false;
        uint32_t next = current_.revision + 1;
        if (!next)
            next = 1;
        fill(current_.value, next);
        current_.publishedMs = now;
        current_.revision = next;
        available_.store(true, std::memory_order_release);
        return true;
    }

    ReadStatus copyLatest(Snapshot<T> &out, TickType_t wait = 0) const
    {
        return copyWith([&out](const Snapshot<T> &value) {
            out = value;
            return ReadStatus::Ok;
        }, wait);
    }

    // Called only by the owning adapter. Copy into caller-owned storage before
    // returning. A rejected version must leave the caller's output unchanged.
    template <class Copy>
    ReadStatus copyWith(Copy copy, TickType_t wait = 0) const
    {
        if (!available_.load(std::memory_order_acquire))
            return ReadStatus::Empty;
        const Guard lock(mutex_, wait);
        if (!lock)
            return ReadStatus::Busy;
        if (!available_.load(std::memory_order_acquire))
            return ReadStatus::Empty;
        return copy(current_);
    }

private:
    class Guard {
    public:
        Guard(SemaphoreHandle_t mutex, TickType_t wait)
            : held_(mutex && xSemaphoreTake(mutex, wait) == pdTRUE ? mutex : nullptr) {}
        Guard(const Guard &) = delete;
        Guard &operator=(const Guard &) = delete;
        ~Guard() { if (held_) xSemaphoreGive(held_); }
        explicit operator bool() const { return held_ != nullptr; }

    private:
        SemaphoreHandle_t held_;
    };

    StaticSemaphore_t storage_{};
    SemaphoreHandle_t mutex_ = nullptr;
    Snapshot<T> current_{};
    std::atomic<bool> available_{false};
};

} // namespace fw::data
