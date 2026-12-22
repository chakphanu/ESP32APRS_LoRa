#pragma once

#include <freertos/FreeRTOS.h>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <functional>

constexpr unsigned MALLOC_CAP_INTERNAL = 1;
constexpr unsigned MALLOC_CAP_8BIT = 2;
constexpr unsigned MALLOC_CAP_SPIRAM = 4;

struct HeapMock {
    std::atomic<bool> psram{true};
    std::atomic<bool> internal{true};
    std::atomic<unsigned> psramCalls{0};
    std::atomic<unsigned> internalCalls{0};
    std::atomic<unsigned> live{0};
};
inline HeapMock heapMock;
inline std::function<void()> duringMalloc;

// The store must not hold its lock around the heap.
inline void *heap_caps_malloc(size_t size, unsigned caps)
{
    assert(!locked);
    const bool psram = caps == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (duringMalloc)
        duringMalloc();
    assert(psram || caps == (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    ++(psram ? heapMock.psramCalls : heapMock.internalCalls);
    if (!(psram ? heapMock.psram : heapMock.internal))
        return nullptr;
    ++heapMock.live;
    return std::malloc(size);
}

inline void heap_caps_free(void *memory)
{
    assert(!locked);
    if (memory)
        --heapMock.live;
    std::free(memory);
}
