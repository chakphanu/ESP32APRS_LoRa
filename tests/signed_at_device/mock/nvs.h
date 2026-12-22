#pragma once
#include "esp_err.h"
using nvs_handle_t = uint32_t;
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };
esp_err_t nvs_open(const char *space, nvs_open_mode_t mode, nvs_handle_t *out);
esp_err_t nvs_get_blob(nvs_handle_t, const char *key, void *out, size_t *size);
esp_err_t nvs_set_blob(nvs_handle_t, const char *key, const void *value, size_t size);
esp_err_t nvs_get_u8(nvs_handle_t, const char *key, uint8_t *out);
esp_err_t nvs_set_u8(nvs_handle_t, const char *key, uint8_t value);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
