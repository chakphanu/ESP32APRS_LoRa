#include "storage/volume.h"
#include <LITTLEFS.h>

namespace fw::storage {

const Volume internalVolume{
    []() -> fs::FS * { return &LITTLEFS; },
    []() -> uint64_t { return LITTLEFS.totalBytes(); },
    []() -> uint64_t { return LITTLEFS.usedBytes(); },
    nullptr};

} // namespace fw::storage
