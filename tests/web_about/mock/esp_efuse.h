#pragma once

// Block 1 of the eFuses, bit by bit, as the driver of ESP-IDF gives it.
#include <cstddef>
#include <cstdint>
#include <cstring>

typedef int esp_err_t;
constexpr esp_err_t ESP_OK = 0;
enum esp_efuse_block_t { EFUSE_BLK1 = 1 };

inline uint32_t efuseBlock1[6];
inline esp_err_t efuseResult = ESP_OK;

inline esp_err_t esp_efuse_read_block(esp_efuse_block_t, void *out, size_t offset, size_t bits)
{
    auto *bytes = static_cast<uint8_t *>(out);
    std::memset(bytes, 0, (bits + 7) / 8);
    for (size_t i = 0; i < bits; ++i)
        if (efuseBlock1[(offset + i) / 32] >> ((offset + i) % 32) & 1)
            bytes[i / 8] |= 1 << (i % 8);
    return efuseResult;
}
