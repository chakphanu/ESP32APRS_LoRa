#include "storage/sd.h"
#include "storage/volume.h"
#include <SD.h>

namespace fw::storage {
namespace {

const char *cardKind()
{
    const uint8_t type = sdCardMounted ? SD.cardType() : CARD_NONE;
    if (type == CARD_NONE)
        return nullptr;
    return type == CARD_MMC ? "MMC" : type == CARD_SD ? "SDSC" : type == CARD_SDHC ? "SDHC/SDXC" : "UNKNOWN";
}

} // namespace

// A card that is not mounted has no files, so nobody writes to it.
const Volume cardVolume{
    []() -> fs::FS * { return sdCardMounted ? &SD : nullptr; },
    []() -> uint64_t { return SD.cardSize(); },
    nullptr,
    cardKind};

} // namespace fw::storage
