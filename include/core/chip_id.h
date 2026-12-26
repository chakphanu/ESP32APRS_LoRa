#pragma once

#include <cstdint>
#include <cstdio>

namespace fw::chip {

// The low 48 bits of getEfuseMac(), in the same order as the MQTT client ID.
inline void formatId(uint64_t value, char (&out)[13])
{
    std::snprintf(out, sizeof(out), "%04X%08X", unsigned(uint16_t(value >> 32)), unsigned(uint32_t(value)));
}

} // namespace fw::chip
