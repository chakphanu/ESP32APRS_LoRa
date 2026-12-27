#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
struct esp_partition_t
{
    size_t size;
};
constexpr int ESP_OK = 0, ESP_PARTITION_TYPE_DATA = 1, ESP_PARTITION_SUBTYPE_DATA_SPIFFS = 0x82;
const esp_partition_t *esp_partition_find_first(int, int, const char *);
int esp_partition_read_raw(const esp_partition_t *, size_t, void *, size_t);
