#pragma once
#include <cstddef>
#include <cstdint>
#define MALLOC_CAP_INTERNAL 1u
#define MALLOC_CAP_RTCRAM 2u
inline size_t mockFreeHeap = 100000, mockRtcSize = 0, mockRtcFree = 0;
inline size_t heap_caps_get_free_size(uint32_t caps) { return caps == MALLOC_CAP_RTCRAM ? mockRtcFree : mockFreeHeap; }
inline size_t heap_caps_get_total_size(uint32_t caps) { return caps == MALLOC_CAP_RTCRAM ? mockRtcSize : 0; }
