#pragma once
#include <cassert>
#include <cstddef>
#include <cstdlib>

// The log buffer is the only block that the code under test takes from here.
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
inline int heapBlocks = 0;
inline bool noHeap = false;
inline void *heap_caps_malloc(size_t size, unsigned caps)
{
    assert(caps == (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    void *block = noHeap ? nullptr : std::malloc(size);
    heapBlocks += block != nullptr;
    return block;
}
inline void heap_caps_free(void *block)
{
    heapBlocks -= block != nullptr;
    std::free(block);
}
