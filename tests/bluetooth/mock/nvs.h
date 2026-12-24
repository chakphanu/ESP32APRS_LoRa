#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
// One space of the flash, which stays over a restart of the device.
using esp_err_t = int;
using nvs_handle_t = uint32_t;
#define ESP_OK 0
#define ESP_ERR_NVS_NOT_FOUND 0x1102
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };
struct MockFlash
{
    std::map<std::string, std::string> saved, open;
    int commits = 0;
    bool broken = false;
};
inline MockFlash nvsFlash;
inline esp_err_t nvs_open(const char *, nvs_open_mode_t mode, nvs_handle_t *out)
{
    *out = 1;
    nvsFlash.open = nvsFlash.saved;
    return nvsFlash.broken || (mode == NVS_READONLY && nvsFlash.saved.empty()) ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
inline esp_err_t nvs_get_blob(nvs_handle_t, const char *key, void *out, size_t *size)
{
    const auto found = nvsFlash.open.find(key);
    if (found == nvsFlash.open.end() || found->second.size() > *size)
        return ESP_ERR_NVS_NOT_FOUND;
    *size = found->second.size();
    memcpy(out, found->second.data(), *size);
    return ESP_OK;
}
inline esp_err_t nvs_set_blob(nvs_handle_t, const char *key, const void *value, size_t size)
{
    nvsFlash.open[key].assign(static_cast<const char *>(value), size);
    return ESP_OK;
}
inline esp_err_t nvs_commit(nvs_handle_t)
{
    nvsFlash.saved = nvsFlash.open;
    ++nvsFlash.commits;
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t) {}
