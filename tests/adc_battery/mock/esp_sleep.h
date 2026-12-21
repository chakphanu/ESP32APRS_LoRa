#pragma once
#include <cstdint>
void esp_sleep_enable_timer_wakeup(uint64_t duration);
void esp_deep_sleep_start();
