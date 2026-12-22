#pragma once
#include <stdint.h>
using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
using nvs_handle_t = uint32_t;
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };
esp_err_t nvs_open(const char *space, nvs_open_mode_t mode, nvs_handle_t *out);
esp_err_t nvs_get_u32(nvs_handle_t, const char *key, uint32_t *out);
esp_err_t nvs_set_u32(nvs_handle_t, const char *key, uint32_t value);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
