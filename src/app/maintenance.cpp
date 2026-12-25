#include <Arduino.h>
#include <WiFi.h>
#include "maintenance.h"
#include "diag.h"
#include "power_lifecycle.h"
#include "regular_restart.h"
#include "app/restart.h"
#include "app/statistics.h"
#include "aprs/task.h"
#include "board/battery.h"
#include "board/i2c_recovery.h"
#include "commands/serial.h"
#include "config.h"
#include "gnss/task.h"
#include "millis_timer.h"
#include "network/wifi.h"
#include "core/chip.h"

static MillisTimer maintenanceTimer;
uint8_t heapCount = 0;

void initMaintenanceTimers()
{
    maintenanceTimer.restart(millis(), 10000);
}

void serviceMaintenance()
{
    const uint32_t maintenanceNowMs = millis();
    if (maintenanceTimer.due(maintenanceNowMs))
    {
        maintenanceTimer.restart(maintenanceNowMs, 10000);
        static MillisTimer stackLogTimer;
        if (stackLogTimer.due(maintenanceNowMs))
        {
            stackLogTimer.restart(maintenanceNowMs, 60000);
            logTaskStacks();
        }
        serviceBattery();
        fw::board::serviceI2cRecovery();
        log_d("Task process APRS=%iuS\t NETWORK=%iuS\t GPS=%iuS\t SERIAL=%iuS\t \n", timerAPRS, timerNetwork, timerGPS, timerSerial);
        log_d("Free heap: %s KB \tMin Heap: %s KB \tWiFi:%s ,RSSI:%s dBm", String((float)ESP.getFreeHeap() / 1000, 1).c_str(), String((float)ESP.getMinFreeHeap() / 1000, 1).c_str(), String(WiFi.SSID()).c_str(), String(WiFi.RSSI()).c_str());
        // log_d("Free Heap: %s KB \tMin Heap: %s KB \tWiFi:%s ,RSSI:%s dBm ,BAT: %0.3fV ,Temp: %0.2fC", String((float)ESP.getFreeHeap() / 1000, 1).c_str(), String(WiFi.SSID()).c_str(), String(WiFi.RSSI()).c_str(), VBat, TempNTC);

        static RegularRestart regularRestart;
        if (regularRestart.due(maintenanceNowMs, config.reset_timeout))
        {
            log_d("Auto Reset System, free heap %u byte", (unsigned int)ESP.getFreeHeap());
            // Never stop WiFi or suspend the scheduler here: blocking WiFi calls
            // under a suspended scheduler corrupt the task lists and turn a
            // planned restart into a random one.
            systemRestart("restart timer");
        }

        // Automatic Restart when heap memory not enough. The pages of the web take about 15 kB
        // for a moment, and no TLS runs here. Not measured on RISC-V, so its old limit stays.
        constexpr uint32_t leastHeap = fw::chip::xtensa ? 40000 : 80000;
        if (ESP.getFreeHeap() < leastHeap)
        {
            if (++heapCount >= 3)
            {
                heapCount = 0;
                log_e("Free heap %u byte", (unsigned int)ESP.getFreeHeap());
                systemRestart("low memory");
            }
            else
            {
                log_e("Free heap %u byte (%d/3)", (unsigned int)ESP.getFreeHeap(), heapCount);
            }
        }
        else
        {
            if (heapCount > 0)
                heapCount--;
        }

        updatePowerActivity();
    }
}
