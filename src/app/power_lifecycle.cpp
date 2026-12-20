#include <Arduino.h>
#include <WiFi.h>
#include <LibAPRSesp.h>
#include <esp_sleep.h>
#include <TinyGPS++.h>
#include <driver/gpio.h>
#include "main.h"
#include "app/tasks.h"
#include "power_lifecycle.h"
#include "board/power.h"
#include "board/power_state.h"
#include "board/pmu.h"
#include "board/pmu_pins.h"
#include "aprs/tx.h"
#include "aprs/beacon.h"
#include "config_persistence.h"
#include "network/link.h"
#include "network/wifi.h"
#include "sensor.h"

using fw::network::aprsClient;

void updatePowerActivity()
{
    if (!((WiFi.isConnected() == true) || (WiFi.softAPgetStationNum() > 0)))
    {
        Sleep_Activate &= ~ACTIVATE_WIFI;
    }

    if ((config.pwr_mode == MODE_B) && config.gnss_enable) // expand sleep delay from GPS moving
    {
        if ((gps.satellites.value() > 3) && (gps.hdop.hdop() < 5) && (gps.speed.kmph() > 10))
        {
            if (config.trk_en)
            {
                if (config.trk_gps)
                {
                    if (SB_SPEED > 10)
                        StandByTick = millis() + (config.trk_slowinterval * 1000);
                }
                else
                {
                    StandByTick = millis() + (config.trk_interval * 1000) + 1000;
                    if (save_mode)
                        save_act = true;
                }
            }
            else if (config.igate_en)
            {
                if (config.igate_gps)
                {
                    StandByTick = millis() + (config.igate_interval * 1000) + 1000;
                    if (save_mode)
                        save_act = true;
                }
            }
            else if (config.digi_en)
            {
                if (config.digi_gps)
                {
                    StandByTick = millis() + (config.digi_interval * 1000) + 1000;
                    if (save_mode)
                        save_act = true;
                }
            }
        }
    }
}

void servicePowerLifecycle()
{
    // Tick one secound
    if (millis() > timeSleep)
    {
        // esp_task_wdt_reset();
        timeSleep = millis() + 1000;

        if (config.pwr_en)
        {
            if (config.pwr_mode == MODE_A) // CPU and Radio active, power down control
            {
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                if (PMU.isCharging())
                {
                    StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                }
#endif
                if (((millis() > StandByTick) || (save_act)) && txIdle())
                {
                    save_act = false;
                    if (save_mode == false)
                    {
                        save_mode = true;
                        log_d("System to save mode A %d Sec", config.pwr_sleep_interval);
                        StandByTick = millis() + (config.pwr_sleep_interval * 1000);
                        if (taskSensorHandle)
                            vTaskSuspend(taskSensorHandle);
                        // Power OFF
                        PowerOff();

#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.disableDC5();
                        PMU.disableALDO1(); // QMC6310,BME280,OLED
                        // PMU.disableALDO3(); //LoRa
                        PMU.disableBLDO2();
                        PMU.disableALDO2();
                        // PMU.disableALDO4(); //GNSS,
                        PMU.disableBLDO1(); // TF Card
                        PMU.disableDC3();
#endif
                        setCpuFrequencyMhz(80);
                        // esp_task_wdt_reset();
                        delay(100);
                    }
                    else
                    {
                        // Wakeup
                        save_mode = false;
                        log_d("System to Wakeup save mode A %d Sec", config.pwr_sleep_interval);
                        // sleep_timer = millis() + (config.pwr_sleep_interval * 1000);
                        StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                        // #if defined(__XTENSA__)
                        //                         setCpuFrequencyMhz(240);
                        // #else
                        setCpuFrequencyMhz(160);
                        // #endif
                        PowerOn();
                        sensorInit(false);
                        delay(100);
                        if (taskSensorHandle)
                            vTaskResume(taskSensorHandle);
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.enableDC5();
                        PMU.enableALDO1();
                        PMU.enableALDO3();
                        PMU.enableBLDO2();
                        PMU.enableALDO2();
                        PMU.enableALDO4();
                        PMU.enableBLDO1();
                        PMU.enableDC3();
#endif
                    }
                }
            }
            else if (config.pwr_mode == MODE_B) // Wake up and wait for delay time to sleepp
            {
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                if (PMU.isCharging())
                {
                    StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                }
#endif
                if (((millis() > StandByTick) || (save_act)) && txIdle())
                {
                    save_act = false;
                    if (!save_mode)
                    {
                        const fw::settings::Pause pause;
                        if (!pause)
                        {
                            save_act = true;
                            return;
                        }
                        if (taskNetworkHandle && !networkIdle.exchange(false))
                        {
                            save_act = true;
                            return;
                        }
                        if (!aprsClient.stopNetworkTask(taskNetworkHandle))
                        {
                            networkIdle = taskNetworkHandle != nullptr;
                            save_act = true;
                            return;
                        }
                        save_mode = true;
                        log_d("System to light sleep Mode B %d Sec", config.pwr_sleep_interval);
                        // sleep_timer = millis() + (config.pwr_sleep_interval * 1000);
                        StandByTick = millis() + (config.pwr_sleep_interval * 1000);
                        stopSensorTask();
                        PowerOff();
                        // adc_power_off();
                        WiFi.disconnect(true); // Disconnect from the network
                        WiFi.persistent(false);
                        WiFi.mode(WIFI_OFF); // Switch WiFi off

                        // vTaskSuspend(taskNetworkHandle);
                        // delay(100);
                        setCpuFrequencyMhz(80);
// esp_task_wdt_deinit();
#ifdef __XTENSA__
#if SOC_PM_SUPPORT_RTC_SLOW_MEM_PD
                        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_ON);
#endif
                        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
#endif
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.disableDC5();
                        PMU.disableALDO1(); // QMC6310,BME280,OLED
                        // PMU.disableALDO3(); //LoRa
                        PMU.disableBLDO2();
                        PMU.disableALDO2();
                        PMU.disableALDO4(); // GNSS,
                        PMU.disableBLDO1(); // TF Card
                        PMU.disableDC3();
                        // esp_sleep_enable_ext0_wakeup((gpio_num_t)PMU_IRQ, LOW);
                        gpio_wakeup_enable((gpio_num_t)PMU_IRQ, GPIO_INTR_LOW_LEVEL);
#else
#if defined(__XTENSA__)
                        esp_sleep_enable_ext0_wakeup((gpio_num_t)config.rf_dio1_gpio, HIGH);
                        // gpio_wakeup_enable ((gpio_num_t)config.rf_dio1_gpio, GPIO_INTR_HIGH_LEVEL);
#else
                        // esp_sleep_enable_ext1_wakeup(0x200, ESP_EXT1_WAKEUP_ALL_LOW);
                        esp_deep_sleep_enable_gpio_wakeup((1 << config.rf_dio1_gpio), ESP_GPIO_WAKEUP_GPIO_HIGH);
#endif
#endif

                        delay(100);
#ifdef __XTENSA__
                        esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW);
                        // gpio_wakeup_enable ((gpio_num_t)0, GPIO_INTR_LOW_LEVEL);
#else
                        // esp_deep_sleep_enable_gpio_wakeup((1<<9), ESP_GPIO_WAKEUP_GPIO_LOW);
                        gpio_wakeup_enable((gpio_num_t)9, GPIO_INTR_LOW_LEVEL);
#endif
                        esp_sleep_enable_timer_wakeup((uint64_t)config.pwr_sleep_interval * uS_TO_S_FACTOR);
                        esp_sleep_enable_gpio_wakeup();
                        esp_light_sleep_start();
                        save_mode = true;
                        save_act = true;
                        StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                    }
                    else
                    {
                        // Wakeup
                        save_mode = false;
                        log_d("System to wakeup sleep Mode B %d Sec", config.pwr_sleep_interval);
                        // sleep_timer = millis() + (config.pwr_sleep_interval * 1000);
                        StandByTick = millis() + (config.pwr_stanby_delay * 1000);
#if defined(__XTENSA__)
                        setCpuFrequencyMhz(240);
#else
                        setCpuFrequencyMhz(160);
#endif
                        // esp_task_wdt_reset();
                        //  esp_task_wdt_init(WDT_TIMEOUT, true); // enable panic so ESP32 restarts
                        //  esp_task_wdt_add(NULL);               // add current thread to WDT watch
                        //  esp_task_wdt_reset();
                        //  adc_power_on();
                        //  WiFi.disconnect(false);  // Reconnect the network
                        //  WiFi.mode(WIFI_STA);    // Switch WiFi off
                        PowerOn();
                        sensorInit(false);
                        delay(100);
                        startNetworkTask();
                        startSensorTask();
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.enableDC5();
                        PMU.enableALDO1();
                        PMU.enableALDO3();
                        PMU.enableBLDO2();
                        PMU.enableALDO2();
                        PMU.enableALDO4();
                        PMU.enableBLDO1();
                        PMU.enableDC3();
#endif
                    }
                }
            }
            else if (config.pwr_mode == MODE_C) // Wake up and wait for event to sleep
            {
                if ((Sleep_Activate == ACTIVATE_OFF) && (millis() > StandByTick) && txIdle())
                {
                    const fw::settings::Pause pause;
                    if (!pause)
                        return;
                    log_d("System to SLEEP Mode %d Sec", config.pwr_sleep_interval);
                    // radioSleep();
                    // esp_deep_sleep_enable_gpio_wakeup(BIT(DEFAULT_WAKEUP_PIN), DEFAULT_WAKEUP_LEVEL));
                    PowerOff();
                    // delay(100);
                    // esp_sleep_enable_ext0_wakeup(GPIO_NUM_14,LOW);
                    radioSleep();
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                    PMU.disableDC5();
                    PMU.disableALDO1();
                    PMU.disableALDO3();
                    PMU.disableBLDO2();
                    PMU.disableALDO2();
                    PMU.disableALDO4();
                    PMU.disableBLDO1();
                    PMU.disableDC3();
#endif

                    delay(100);
#ifdef __XTENSA__
                    esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW);
#else
                    esp_deep_sleep_enable_gpio_wakeup((1 << 9), ESP_GPIO_WAKEUP_GPIO_LOW);
#endif
                    esp_sleep_enable_timer_wakeup((uint64_t)config.pwr_sleep_interval * uS_TO_S_FACTOR);
                    esp_deep_sleep_start();
                }
            }
        }
        // if (ESP.getFreeHeap() < 60000)
        //     esp_restart();
        // Serial.println(String(ESP.getFreeHeap()));
    }
}
