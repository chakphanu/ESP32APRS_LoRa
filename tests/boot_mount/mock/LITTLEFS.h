#pragma once
#include <cstddef>
#include <cstdint>

namespace fs {
struct LITTLEFSFS
{
    // As the VFS of the core: the base path is kept by its address, not copied.
    const char *mountpoint = nullptr;
    bool mounts = true, formatted = false;
    bool begin(bool format, const char *basePath, uint8_t, const char *)
    {
        if (!mounts && !format)
            return false;
        formatted = format;
        mountpoint = basePath;
        return true;
    }
    size_t totalBytes() { return 0; }
    size_t usedBytes() { return 0; }
};
} // namespace fs
