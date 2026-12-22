#pragma once
#include <cstdint>
constexpr int ESP_GPIO_WAKEUP_GPIO_LOW = 0, ESP_GPIO_WAKEUP_GPIO_HIGH = 1;
constexpr int ESP_OK = 0;
constexpr int ESP_EXT1_WAKEUP_ALL_LOW = 0;
constexpr int ESP_PD_DOMAIN_RTC_PERIPH = 0, ESP_PD_DOMAIN_RTC_SLOW_MEM = 1, ESP_PD_OPTION_ON = 0;
constexpr int ESP_SLEEP_WAKEUP_ALL = 1;
int esp_sleep_disable_wakeup_source(int);
void esp_sleep_pd_config(int, int);
int esp_sleep_enable_ext0_wakeup(int, int);
void esp_sleep_enable_ext1_wakeup(int, int);
void esp_deep_sleep_enable_gpio_wakeup(int, int);
void esp_sleep_enable_timer_wakeup(uint64_t);
void esp_sleep_enable_gpio_wakeup();
int esp_light_sleep_start();
void esp_deep_sleep_start();
