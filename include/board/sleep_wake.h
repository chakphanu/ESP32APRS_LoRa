#pragma once

// Sleep and wake where the chips differ: an Xtensa chip can keep the pin of the button with
// its RTC, a RISC-V chip wakes by a GPIO. Each has functions that the other one lacks.
#include <driver/gpio.h>
#include <esp_sleep.h>
#ifdef __XTENSA__
#include <driver/rtc_io.h>
#endif

namespace fw::board {

#ifdef __XTENSA__
// What a light sleep has to keep powered for the RTC.
inline void keepRtcPowered()
{
#if SOC_PM_SUPPORT_RTC_SLOW_MEM_PD
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_ON);
#endif
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
}
inline void wakeFromSleepByButton() { esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW); }
// The sleep leaves the button with the RTC, where digitalRead() does not see it.
inline void takeButtonBackAfterSleep() { rtc_gpio_deinit(GPIO_NUM_0); }
inline void wakeFromDeepSleepByButton() { esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW); }
#else
inline void keepRtcPowered() {}
inline void wakeFromSleepByButton() { gpio_wakeup_enable((gpio_num_t)9, GPIO_INTR_LOW_LEVEL); }
inline void takeButtonBackAfterSleep() {}
inline void wakeFromDeepSleepByButton() { esp_deep_sleep_enable_gpio_wakeup((1 << 9), ESP_GPIO_WAKEUP_GPIO_LOW); }
#endif

} // namespace fw::board
