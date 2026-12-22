#pragma once

namespace fw::messages {

// The key of a new device. It is the same in all of them and stands in this source, so
// it keeps nothing secret. Do not change it: stations that use it would no longer
// understand each other.
constexpr char factoryKey[] = "8EC8233E91D59B0164C24E771BA66307";

} // namespace fw::messages
