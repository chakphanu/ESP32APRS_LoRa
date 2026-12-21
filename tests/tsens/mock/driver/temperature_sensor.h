#pragma once

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;
struct temperature_sensor_config_t {
    int range_min;
    int range_max;
};
#define TEMPERATURE_SENSOR_CONFIG_DEFAULT(min, max) {min, max}

struct MockSensor {};
using temperature_sensor_handle_t = MockSensor *;
esp_err_t temperature_sensor_install(const temperature_sensor_config_t *config,
                                     temperature_sensor_handle_t *handle);
esp_err_t temperature_sensor_enable(temperature_sensor_handle_t handle);
esp_err_t temperature_sensor_uninstall(temperature_sensor_handle_t handle);
esp_err_t temperature_sensor_get_celsius(temperature_sensor_handle_t handle, float *out);
