#pragma once

#include "../core/features.h"
#include <stdint.h>

namespace fs {
class FS;
}

namespace fw::storage {

// A file system of the device, for who lists, reads and removes its files.
struct Volume
{
    fs::FS *(*files)();  // Null while there are none to open or change.
    uint64_t (*total)(); // Bytes of the volume. Ask only while files() has some.
    uint64_t (*used)();  // Null where the volume does not tell.
    const char *(*kind)(); // Of a card: its type, null without one that can be read. Else null.
};

extern const Volume internalVolume; // LittleFS, in the flash of every board.
extern const Volume cardVolume;     // The SD card. Only of the part sd.

// The card reader of this product, null without one.
inline const Volume *cardReader()
{
    if constexpr (feature::sdCard)
        return &cardVolume;
    else
        return nullptr;
}

} // namespace fw::storage
