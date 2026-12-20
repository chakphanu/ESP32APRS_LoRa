#pragma once

namespace fw::network {

// Read the latest settings while serializing SNTP updates. The network retry
// includes the original fallback server; Web applies omit it.
void applyConfiguredNtp(bool useFallback);

} // namespace fw::network
