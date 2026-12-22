#include "main.h"
#include "setup.h"
#include <LibAPRSesp.h>
#include "board/power_state.h"
#include "app/power_activity.h"

// Puts requested settings into the chips. A frame that is queued or on air goes
// out first, with the settings it was queued for.
static void runSetups()
{
    if (fw::radio::setupWaiting(1) && !ax25_stateTx)
    {
        fw::radio::beginSetup(1);
        APRS_init(&config); // APRS_radioStatus() tells how it went.
        fw::radio::endSetup(1);
    }
#ifdef RF2
    if (fw::radio::setupWaiting(2) && !APRS_rf2TxBusy())
    {
        fw::radio::beginSetup(2);
        APRS_init2(&config);
        fw::radio::endSetup(2);
    }
#endif
}

void taskAPRSPoll(void *)
{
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
            runSetups();
            if (APRS_poll())
            {
                fw::power::noteActivity();
            }
        }
    }
}
