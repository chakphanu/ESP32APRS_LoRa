#include <Arduino.h>
#include "input.h"
#include "main.h"
#include "board/boot_pin.h"
#include "display/runtime.h"
#include "messaging/signed_at.h"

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
            defaultConfig(config); // No other task runs yet.
            if (!fw::signed_at::forgetKey())
                log_e("The key of the signed commands is still stored");
            log_d("Manual Default configure!");
#ifdef OLED
            showFactoryResetMessage();
#endif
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

#ifndef BUOY
#include <WiFi.h>
#include <esp_sleep.h>
#include "app/tasks.h"
#include "power_lifecycle.h"
#include "aprs/beacon.h"
#include "aprs/intervals.h"
#include "board/power.h"
#include "board/power_state.h"
#include "app/power_activity.h"
#include "config_persistence.h"
#include "network/mqtt_link.h"
#include "network/wifi.h"

void serviceInput()
{
#ifdef APRS_LORA_HT
    if (encoder0PosPrev != encoder0Pos)
    {
        if (encoder0Pos > 7)
        {
            encoder0Pos = 0;
        }
        if (encoder0Pos < 0)
        {
            encoder0Pos = 7;
        }
        curTab = (uint8_t)encoder0Pos; // Set current tab
        encoder0PosPrev = encoder0Pos;
        requestDisplayPage();
    }
#endif
    if (digitalRead(BOOT_PIN) == LOW)
    {
        btn_count++;
        if (btn_count > 200) // Push BOOT >2sec
        {
            btn_count = 0;
            if (curTab == 0)
            {
                requestDisplayPage();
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
                    const fw::settings::Pause pause;
                    if (!pause || !taskNetworkHandle || !networkIdle.exchange(false))
                        msgBox("WiFi BUSY");
                    else if (manualWiFi)
                    {
                        manualWiFi = false;
                        msgBox("WiFi OFF");
#ifdef MQTT
                        fw::network::mqttLink.parked();
#endif
                        vTaskSuspend(taskNetworkHandle);
                        networkIdle = true;
                        WiFi.disconnect(true); // Disconnect from the network
                        WiFi.persistent(false);
                        WiFi.mode(WIFI_OFF); // Switch WiFi off
                    }
                    else
                    {
                        manualWiFi = true;
                        msgBox("WiFi ON");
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
                requestDisplayPage();
#ifdef ST7735_LED_K_Pin
                ledcWrite(ST7735_LED_K_Pin, (uint32_t)config.disp_brightness);
#endif

#ifndef APRS_LORA_HT
                // if (oledSleepTimeout > 0)
                //{
                curTab++;
                if (curTab > 7)
                    curTab = 0;
                //}
                log_d("curTab=%d", curTab);
#endif
            }
        }
        btn_count = 0;
    }
}
#endif
