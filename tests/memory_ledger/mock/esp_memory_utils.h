#pragma once
#include <cstddef>
// The blocks in this range stand for those in PSRAM.
inline const char *mockPsram = nullptr;
inline size_t mockPsramBytes = 0;
inline bool esp_ptr_external_ram(const void *block)
{
    const char *at = static_cast<const char *>(block);
    return mockPsram && at >= mockPsram && at < mockPsram + mockPsramBytes;
}
