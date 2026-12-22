#pragma once
#include <cstdint>
constexpr int ESP_SLEEP_WAKEUP_ALL = 1;
int esp_sleep_disable_wakeup_source(int source);
void esp_sleep_enable_timer_wakeup(uint64_t duration);
void esp_deep_sleep_start();
