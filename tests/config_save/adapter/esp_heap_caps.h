#pragma once

#include <cassert>
#include <cstdlib>

constexpr unsigned MALLOC_CAP_INTERNAL = 1;
constexpr unsigned MALLOC_CAP_8BIT = 2;
constexpr unsigned MALLOC_CAP_SPIRAM = 4;
inline bool failPsram = false;
inline bool failInternal = false;
inline unsigned psramAllocations = 0;
inline unsigned internalAllocations = 0;
inline size_t internalAlignment = 0;
inline size_t psramAlignment = 0;

inline void *heap_caps_aligned_alloc(size_t alignment, size_t size, unsigned caps)
{
    assert(alignment && size % alignment == 0);
    if (caps == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))
    {
        ++psramAllocations;
        psramAlignment = alignment;
        return failPsram ? nullptr : std::aligned_alloc(alignment, size);
    }
    assert(caps == (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    ++internalAllocations;
    internalAlignment = alignment;
    return failInternal ? nullptr : std::aligned_alloc(alignment, size);
}
