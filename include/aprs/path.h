#pragma once

#include <string_view>

namespace fw::aprs {

// Borrows a path from a literal or the current configuration for immediate use.
std::string_view getPathView(int idx);

} // namespace fw::aprs
