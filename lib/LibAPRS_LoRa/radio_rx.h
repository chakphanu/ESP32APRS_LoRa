#pragma once

#include <atomic>
#include <stdint.h>

// One state word per receiver. Only the poll task arms or disables it.
// The FIFO worker publishes the payload and signal before setting Ready.
class RadioRx
{
    enum : uint32_t { Disabled, Listening, FifoPending, Ready };
    std::atomic<uint32_t> phase{Disabled};
    // Check the target ELF for IRAM placement of the SDK atomic helpers.

public:
    void arm() { phase.store(Listening, std::memory_order_release); }
    void disable() { phase.store(Disabled, std::memory_order_release); }
    bool listening() const { return phase.load(std::memory_order_relaxed) == Listening; }
    bool disabled() const { return phase.load(std::memory_order_relaxed) == Disabled; }

    // A packet or FIFO edge already published by the ISR takes precedence.
    bool tryPause()
    {
        uint32_t expected = Listening;
        return phase.compare_exchange_strong(expected, Disabled, std::memory_order_acq_rel);
    }

    // GCC otherwise emits shared helpers in flash on dual-radio builds.
    __attribute__((always_inline)) void onDone()
    {
        uint32_t expected = Listening;
        phase.compare_exchange_strong(expected, Ready, std::memory_order_release, std::memory_order_relaxed);
    }

    __attribute__((always_inline)) void onFifo()
    {
        uint32_t expected = Listening;
        phase.compare_exchange_strong(expected, FifoPending, std::memory_order_release, std::memory_order_relaxed);
    }

    bool pending() const { return phase.load(std::memory_order_relaxed) == FifoPending; }

    // Claim the edge before SPI, so an edge during the transfer stays pending.
    bool takeFifo()
    {
        uint32_t expected = FifoPending;
        return phase.compare_exchange_strong(expected, Listening, std::memory_order_acquire);
    }

    // Serialized with disable() by fifoMutex. Ignore surplus edges at completion.
    void finishFifo() { phase.store(Ready, std::memory_order_release); }

    bool ready() const { return phase.load(std::memory_order_relaxed) == Ready; }

    bool takeReady()
    {
        if (phase.load(std::memory_order_relaxed) != Ready)
            return false;
        uint32_t expected = Ready;
        return phase.compare_exchange_strong(expected, Disabled, std::memory_order_acquire);
    }
};
