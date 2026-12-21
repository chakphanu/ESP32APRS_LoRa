#pragma once

#include <stdint.h>
#include <type_traits>

namespace fw::data {

enum class ReadStatus : uint8_t { Ok, Empty, Busy, ConfigChanged };

// A value and its publication identity travel together, including on the host.
template <class T>
struct Snapshot {
    static_assert(std::is_trivially_copyable_v<T>, "Snapshots require value semantics");
    T value;
    uint32_t revision;
    uint32_t publishedMs;
};

} // namespace fw::data
