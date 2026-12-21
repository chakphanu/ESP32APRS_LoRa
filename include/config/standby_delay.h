#pragma once

#include <atomic>
#include <stdint.h>

namespace fw::settings {

namespace detail {
inline std::atomic<uint32_t> publishedStandbyMs{0};
}

// The settings owner publishes at boot and before releasing a successful
// live edit. Only this scalar is exposed to producers; other settings need
// a coherent Read. A failed file save does not roll back the live edit.
inline void publishStandbyDelay(uint16_t seconds)
{
    detail::publishedStandbyMs.store(seconds * 1000UL, std::memory_order_release);
}

inline uint32_t standbyDelayMs()
{
    return detail::publishedStandbyMs.load(std::memory_order_acquire);
}

} // namespace fw::settings
