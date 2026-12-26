#include "board/chip_psram.h"
#include <sdkconfig.h>
#ifdef CONFIG_IDF_TARGET_ESP32S3
#include <esp_efuse.h>
#endif

namespace fw::board {

int32_t chipPsramBytes()
{
#ifdef CONFIG_IDF_TARGET_ESP32S3
    // PSRAM_CAP and its third bit, at the places that esptool reads.
    uint8_t low = 0, high = 0;
    if (esp_efuse_read_block(EFUSE_BLK1, &low, 4 * 32 + 3, 2) != ESP_OK ||
        esp_efuse_read_block(EFUSE_BLK1, &high, 5 * 32 + 19, 1) != ESP_OK)
        return -1;
    constexpr int32_t megabytes[] = {0, 8, 2, 16, 4};
    const unsigned code = unsigned(high) << 2 | low;
    return code < sizeof(megabytes) / sizeof(megabytes[0]) ? megabytes[code] * 1024 * 1024 : -1;
#else
    return -1;
#endif
}

} // namespace fw::board
