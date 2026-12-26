#include "main.h"
#include "setup.h"
#include <LibAPRSesp.h>
#include "board/power_state.h"
#include "app/power_activity.h"

std::atomic<bool> AFSKInitAct{false}; // taskAPRS has initialized the radios.
std::atomic<bool> radioPollStarted{false};

void taskAPRSPoll(void *)
{
    radioPollStarted = true;
    // esp_task_wdt_config_t twdt_config = {
    //     .timeout_ms = 10000,                             // 10 seconds
    //     .idle_core_mask = (1 << portNUM_PROCESSORS) - 1, // Bitmask of all cores
    //     .trigger_panic = false,
    // };
    // esp_task_wdt_init(&twdt_config); // enable panic so ESP32 restarts
    // esp_task_wdt_add(taskAPRSPollHandle);
    for (;;)
    {
        vTaskDelay(10 / portTICK_PERIOD_MS);
        if (AFSKInitAct == true)
        {
            // esp_task_wdt_reset();
            fw::radio::followSettings();
            if (APRS_poll())
            {
                fw::power::noteActivity();
            }
        }
    }
}
