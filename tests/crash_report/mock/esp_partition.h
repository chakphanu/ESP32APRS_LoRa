#pragma once
struct esp_partition_t {};
enum { ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP };
const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label);
