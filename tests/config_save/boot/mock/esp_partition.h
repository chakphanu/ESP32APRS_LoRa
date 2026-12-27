#pragma once
#include <cassert>
#include <cstdint>
#include <cstring>

constexpr int ESP_OK = 0;
constexpr int ESP_PARTITION_TYPE_DATA = 1;
constexpr int ESP_PARTITION_SUBTYPE_DATA_SPIFFS = 0x82;
struct esp_partition_t { size_t size; };
inline esp_partition_t testPartition{1025};
inline bool found = true, readFailure = false, erased = false;
inline unsigned flashReads = 0;
inline const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label)
{
    assert(type == ESP_PARTITION_TYPE_DATA && subtype == ESP_PARTITION_SUBTYPE_DATA_SPIFFS);
    assert(!std::strcmp(label, "spiffs"));
    return found ? &testPartition : nullptr;
}
inline int esp_partition_read_raw(const esp_partition_t *part, size_t offset, void *data, size_t size)
{
    assert(part == &testPartition && size && offset + size <= part->size);
    ++flashReads;
    if (readFailure)
        return -1;
    std::memset(data, 0xff, size);
    if (!erased && offset + size == part->size)
        static_cast<uint8_t *>(data)[size - 1] = 0;
    return ESP_OK;
}
