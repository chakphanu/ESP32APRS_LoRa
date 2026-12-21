#include <Arduino.h>
#include <WiFi.h>
#include "maintenance.h"
#include "diag.h"
#include "power_lifecycle.h"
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

long autoResetTimeout = 0;
static MillisTimer maintenanceTimer;
uint8_t heapCount = 0;

void initMaintenanceTimers()
{
    maintenanceTimer.restart(millis(), 10000);
    upTimeStamp = millis() / 1000;
    autoResetTimeout = millis() + ((long)config.reset_timeout * 60000);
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

        if ((config.reset_timeout > 0) && (millis() > autoResetTimeout))
        {
            autoResetTimeout = millis() + (config.reset_timeout * 60000);
            log_d("Auto Reset System, free heap %u byte", (unsigned int)ESP.getFreeHeap());
            // Never stop WiFi or suspend the scheduler here: blocking WiFi calls
            // under a suspended scheduler corrupt the task lists and turn a
            // planned restart into a random one.
            systemRestart("auto reset timer");
        }

        // Automatic Restart when heap memory not enough
        #ifdef __XTENSA__
        if (ESP.getFreeHeap() < 60000)
        #else
        if (ESP.getFreeHeap() < 80000)
        #endif
        {
            if (++heapCount >= 3)
            {
                heapCount = 0;
                log_e("Free heap %u byte", (unsigned int)ESP.getFreeHeap());
                systemRestart("low heap");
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
