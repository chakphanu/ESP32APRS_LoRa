#pragma once

#include <stdint.h>

namespace fw::network {

// Wait before the next attempt on a server: 5, 10, 20, 40, then 60 s.
constexpr uint32_t nextRetryMs(uint32_t lastMs)
{
    return !lastMs ? 5000 : lastMs >= 30000 ? 60000 : lastMs * 2;
}

} // namespace fw::network
