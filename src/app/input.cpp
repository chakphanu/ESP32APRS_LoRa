#include <Arduino.h>
#include "app/memory_ledger.h"
#include "input.h"
#include "encoder.h"
#include "main.h"
#include "board/boot_pin.h"
#include "config_persistence.h"
#include "display/present.h"
#include "display/runtime.h"
#include "messaging/signed_at.h"
#include <WiFi.h>
#include <esp_sleep.h>
#include "app/tasks.h"
#include "power_lifecycle.h"
#include "aprs/beacon.h"
#include "aprs/intervals.h"
#include "board/power.h"
#include "board/power_state.h"
#include "board/profile.h"
#include "app/power_activity.h"
#include "network/mqtt_link.h"
#include "network/wifi.h"

int btn_count = 0;

void checkFactoryResetButton(int BootReason)
{
    if (BootReason != ESP_RST_DEEPSLEEP)
    {
        pinMode(BOOT_PIN, INPUT_PULLUP);
        if (digitalRead(BOOT_PIN) == LOW)
        {
            // The factory settings stay in RAM, but whoever presses this button wants no
            // commands of strangers, and least of all again after the next restart.
            if (config.message_commands != fw::CommandMode::Off &&
                fw::signed_at::setMode(fw::CommandMode::Off) != fw::signed_at::Switched::Ok)
                log_e("Commands by message are off, but only until the next restart");
            fw::settings::dropOwedSave();
            defaultConfig(config); // No other task runs yet.
            if (!fw::signed_at::forgetKey())
                log_e("The key of the signed commands is still stored");
            log_d("Manual Default configure!");
            if constexpr (fw::display::oled)
                showFactoryResetMessage();
            while (digitalRead(BOOT_PIN) == LOW)
            {
                delay(500);
                LED_Status(255, 255, 255);
                delay(500);
                LED_Status(0, 0, 0);
            }
        }
    }
    LED_Status(0, 0, 0);
}

// Claims taskNetwork at its safe point. A pass takes some milliseconds, and seconds only while it
// connects. The saves that the task may wait for go on meanwhile.
static bool parkNetwork()
{
    constexpr uint32_t waitMs = 1000;
    if (!taskNetworkHandle)
        return false;
    for (const uint32_t start = millis(); !networkIdle.exchange(false);)
    {
        if (millis() - start >= waitMs)
            return false;
        fw::settings::service();
        delay(1);
    }
    return true;
}

void serviceInput()
{
    if constexpr (!fw::feature::buoy)
    {
        serviceEncoder();
        if (digitalRead(BOOT_PIN) == LOW)
        {
            btn_count++;
            if (btn_count > 200) // Push BOOT >2sec
            {
                btn_count = 0;
                if (curTab == 0)
                {
                    selectDisplayPage();
                    if (gps_mode)
                        gps_mode = false;
                    else
                        gps_mode = true;
                    msgBox("GPS SWAP");
                    while (digitalRead(BOOT_PIN) == LOW)
                    {
                        fw::settings::service();
                        delay(100);
                    }
                }
                else if (curTab == 4) // System display
                {
                    msgBox("POWER OFF");
                    while (digitalRead(BOOT_PIN) == LOW)
                    {
                        fw::settings::service();
                        delay(100);
                    }
                    if (!shutdownFromButton())
                        msgBox("POWER BUSY");
                }
                else if (curTab == 6) // Wifi display
                {
                    {
                        const bool parked = parkNetwork();
                        const fw::settings::Pause pause;
                        if (!parked || !pause)
                        {
                            if (parked)
                                networkIdle = true;
                            msgBox("WiFi BUSY");
                        }
                        else if (manualWiFi)
                        {
                            manualWiFi = false;
                            msgBox("WiFi OFF");
                            fw::network::mqttLink.parked();
                            vTaskSuspend(taskNetworkHandle);
                            networkIdle = true;
                            WiFi.disconnect(true); // Disconnect from the network
                            WiFi.persistent(false);
                            WiFi.mode(WIFI_OFF); // Switch WiFi off
                            fw::memory::noteMemory("WiFi", fw::memory::Kind::Estimate, 0);
                        }
                        else
                        {
                            manualWiFi = true;
                            msgBox("WiFi ON");
                            // taskNetwork owns the radio and switches it on as the settings say.
                            wifiConfigApplyRequest();
                            networkIdle = true;
                            vTaskResume(taskNetworkHandle);
                        }
                    }
                    while (digitalRead(BOOT_PIN) == LOW)
                    {
                        fw::settings::service();
                        delay(100);
                    }
                }
                else if (curTab == 1) // Status display
                {
                    msgBox("MANUAL TX");
                    while (digitalRead(BOOT_PIN) == LOW)
                    {
                        fw::settings::service();
                        delay(100);
                    }
                    EVENT_TX_POSITION = 6;
                    tx_interval = fw::aprs::trackerInterval();
                }
            }
            else
            {
            }
        }
        else
        {
            if (btn_count > 0)
            {
                log_d("btn_count=%d", btn_count);
                if (btn_count > 25) // Push BOOT 10sec to Factory Default
                {
                    // digitalWrite(LED_RX, LOW);
                    // digitalWrite(LED_TX, LOW);
                    // defaultConfig();
                    // log_d("SYSTEM REBOOT NOW!");
                    // esp_restart();
                }
                else
                {
                    fw::power::noteActivity();
                    [[maybe_unused]] const bool nextPage = pressDisplayButton();
                    if (!fw::board::hasEncoder) // The encoder turns the pages where there is one.
                    {
                        if (nextPage && ++curTab > 7)
                            curTab = 0;
                        log_d("curTab=%d", curTab);
                    }
                }
            }
            btn_count = 0;
        }
    }
}
