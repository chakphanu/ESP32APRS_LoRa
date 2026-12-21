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

namespace {

struct PowerSettings
{
    PowerControl control;
    bool enabled;
    uint8_t mode;
    uint16_t sleepSeconds;
    uint16_t standbySeconds;
    int8_t radioWakePin;
    uint8_t brightness;
};

bool readPowerSettings(PowerSettings &settings)
{
    const fw::settings::Read read;
    if (!read)
        return false;

    settings = {{config.pwr_gpio, config.pwr_active}, config.pwr_en, config.pwr_mode,
                config.pwr_sleep_interval, config.pwr_stanby_delay, config.rf_dio1_gpio,
                config.disp_brightness};
    return true;
}

enum class Phase { Awake, ParkedA, RestoreA, RestoreB, Starting };

// Owned by loopTask. Maintain the settings used to cut power until restoration.
Phase phase = Phase::Awake;
PowerSettings parkedSettings{};
bool retryAdmissionB = false;
uint32_t lastRetryAttempt = 0;
constexpr uint32_t retryMs = 1000;
bool restoreClockPending = false;
bool boardPowered = false;
uint8_t nextBoardRail = 0;
uint8_t nextPmuRail = 0;

bool controlChanged(const PowerControl &a, const PowerControl &b)
{
    return a.gpio != b.gpio || a.active != b.active;
}

bool tasksMissing()
{
    return !taskNetworkHandle || !taskSensorHandle;
}

bool lowBatteryCut()
{
#ifdef BUOY
    // The battery service may cut power independently of this coordinator.
    return !pwr_status && VBat < 3.3F;
#else
    return false;
#endif
}

void startMissingTasks()
{
    if (!taskNetworkHandle)
        startNetworkTask();
    if (!taskSensorHandle)
        startSensorTask();
    lastRetryAttempt = millis();
    phase = tasksMissing() ? Phase::Starting : Phase::Awake;
}

void disablePmuRails(bool disableGnss)
{
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    PMU.disableDC5();
    PMU.disableALDO1(); // QMC6310, BME280, OLED
    PMU.disableBLDO2();
    PMU.disableALDO2();
    if (disableGnss)
        PMU.disableALDO4(); // GNSS
    PMU.disableBLDO1(); // TF card
    PMU.disableDC3();
#else
    (void)disableGnss;
#endif
}

bool enablePmuRails()
{
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    using Pmu = decltype(PMU);
    static constexpr bool (Pmu::*rails[])() = {
        &Pmu::enableDC5, &Pmu::enableALDO1, &Pmu::enableALDO3, &Pmu::enableBLDO2,
        &Pmu::enableALDO2, &Pmu::enableALDO4, &Pmu::enableBLDO1, &Pmu::enableDC3
    };
    while (nextPmuRail < sizeof(rails) / sizeof(rails[0]))
    {
        if (!(PMU.*rails[nextPmuRail])())
            return false;
        ++nextPmuRail;
    }
#endif
    return true;
}

bool restoreClock()
{
    if (!restoreClockPending)
        return true;

    const RadioRestoreGuard guard;
    if (!guard)
        return false;

    if (phase == Phase::RestoreA)
        setCpuFrequencyMhz(160);
    else
    {
#ifdef __XTENSA__
        setCpuFrequencyMhz(240);
#else
        setCpuFrequencyMhz(160);
#endif
    }
    restoreClockPending = false;
    return true;
}

bool restoreBoardPower(const PowerSettings &current)
{
    if (boardPowered)
        return true;

    if (!RestoreBoardRails(nextBoardRail))
        return false;

    {
        // A radio transaction could have started while awaiting the PMU.
        const RadioRestoreGuard guard;
        if (!guard)
            return false;
        PowerOnGPIO(parkedSettings.control);
    }
    PowerOnDisplay(current.brightness);
    boardPowered = true;
    return true;
}

void restorePower(const PowerSettings &current)
{
    if (lowBatteryCut() || !restoreClock() || !restoreBoardPower(current) || !enablePmuRails())
    {
        lastRetryAttempt = millis();
        return;
    }
    delay(100);
    sensorInit(false);

    StandByTick = millis() + (current.standbySeconds * 1000UL);
    save_mode = false;
    save_act = false;
    retryAdmissionB = false;
    if (phase == Phase::RestoreA)
    {
        if (taskSensorHandle)
            vTaskResume(taskSensorHandle);
        phase = Phase::Awake;
    }
    else
        startMissingTasks();
}

void beginRestore(const PowerSettings &entered, const PowerSettings &current)
{
    parkedSettings = entered;
    phase = entered.mode == MODE_A ? Phase::RestoreA : Phase::RestoreB;
    restoreClockPending = true;
    boardPowered = false;
    nextBoardRail = 0;
    nextPmuRail = 0;
    restorePower(current);
}

void deferWhileCharging(const PowerSettings &settings)
{
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    if (PMU.isCharging())
        StandByTick = millis() + (settings.standbySeconds * 1000UL);
#else
    (void)settings;
#endif
}

void enterA(const PowerSettings &settings)
{
    parkedSettings = settings;
    phase = Phase::ParkedA;
    save_mode = true;
    log_d("System to save mode A %d Sec", settings.sleepSeconds);
    StandByTick = millis() + (settings.sleepSeconds * 1000UL);
    if (taskSensorHandle)
        vTaskSuspend(taskSensorHandle);
    PowerOff(settings.control);
    disablePmuRails(false);
    setCpuFrequencyMhz(80);
    delay(100);
}

bool sleepB(PowerSettings &settings)
{
    // Keep the existing socket/task and settings rollback order.
    const fw::settings::Pause pause;
    if (!pause)
    {
        retryAdmissionB = true;
        return false;
    }
    // Pause can wait for a writer. Recheck before stopping either task.
    if (!readPowerSettings(settings))
    {
        retryAdmissionB = true;
        return false;
    }
    if (!settings.enabled || settings.mode != MODE_B)
    {
        retryAdmissionB = false;
        return false;
    }
    if (!txIdle())
    {
        retryAdmissionB = true;
        return false;
    }
    if (taskNetworkHandle && !networkIdle.exchange(false))
    {
        retryAdmissionB = true;
        return false;
    }
    // The manual Wi-Fi button owns a suspended task. The idle claim also
    // excludes ordinary network work, which waits here only on finite delays.
    if (taskNetworkHandle && eTaskGetState(taskNetworkHandle) == eSuspended)
    {
        networkIdle = true;
        retryAdmissionB = true;
        return false;
    }
    if (!aprsClient.stopNetworkTask(taskNetworkHandle))
    {
        networkIdle = taskNetworkHandle != nullptr;
        retryAdmissionB = true;
        return false;
    }

    save_mode = true;
    log_d("System to light sleep Mode B %d Sec", settings.sleepSeconds);
    StandByTick = millis() + (settings.sleepSeconds * 1000UL);
    stopSensorTask();

    PowerOff(settings.control);
    WiFi.disconnect(true);
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    setCpuFrequencyMhz(80);
#ifdef __XTENSA__
#if SOC_PM_SUPPORT_RTC_SLOW_MEM_PD
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_ON);
#endif
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
#endif
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    disablePmuRails(true);
    gpio_wakeup_enable((gpio_num_t)PMU_IRQ, GPIO_INTR_LOW_LEVEL);
#elif defined(__XTENSA__)
    esp_sleep_enable_ext0_wakeup((gpio_num_t)settings.radioWakePin, HIGH);
#else
    esp_deep_sleep_enable_gpio_wakeup((1 << settings.radioWakePin), ESP_GPIO_WAKEUP_GPIO_HIGH);
#endif
    delay(100);
#ifdef __XTENSA__
    esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW);
#else
    gpio_wakeup_enable((gpio_num_t)9, GPIO_INTR_LOW_LEVEL);
#endif
    esp_sleep_enable_timer_wakeup((uint64_t)settings.sleepSeconds * uS_TO_S_FACTOR);
    esp_sleep_enable_gpio_wakeup();
    esp_light_sleep_start();
    return true;
}

void sleepC(const PowerSettings &settings)
{
    const fw::settings::Pause pause;
    if (!pause)
        return;
    log_d("System to SLEEP Mode %d Sec", settings.sleepSeconds);
    PowerOff(settings.control);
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
    esp_sleep_enable_timer_wakeup((uint64_t)settings.sleepSeconds * uS_TO_S_FACTOR);
    esp_deep_sleep_start();
}

} // namespace

void servicePowerLifecycle()
{
    const bool batteryCut = lowBatteryCut();

    if (phase == Phase::ParkedA)
    {
        if (batteryCut)
            return;
        PowerSettings current = parkedSettings;
        const bool read = readPowerSettings(current);
        if (read && (!current.enabled || current.mode != MODE_A ||
                     controlChanged(current.control, parkedSettings.control)))
        {
            beginRestore(parkedSettings, current);
            return;
        }

        if (millis() > timeSleep)
        {
            timeSleep = millis() + 1000;
            if (read)
                deferWhileCharging(current);
            if (((millis() > StandByTick) || save_act) && txIdle())
                beginRestore(parkedSettings, current);
        }
        return;
    }

    if (phase == Phase::RestoreA || phase == Phase::RestoreB)
    {
        if (!batteryCut && uint32_t(millis() - lastRetryAttempt) >= retryMs)
        {
            PowerSettings current = parkedSettings;
            readPowerSettings(current);
            restorePower(current);
        }
        return;
    }

    // A failed boot create and a partial B wake use the same retry path.
    // A non-null handle can be manually suspended, so leave it alone.
    if (!batteryCut && tasksMissing())
    {
        if (phase == Phase::Awake)
        {
            lastRetryAttempt = millis();
            phase = Phase::Starting;
        }
        if (pwr_status && uint32_t(millis() - lastRetryAttempt) >= retryMs)
            startMissingTasks();
        return;
    }

    if (!(millis() > timeSleep))
        return;
    timeSleep = millis() + 1000;

    PowerSettings settings;
    if (!readPowerSettings(settings))
        return;

    if (!settings.enabled || settings.mode != MODE_B)
        retryAdmissionB = false;
    if (!settings.enabled)
        return;

    if (settings.mode == MODE_A || settings.mode == MODE_B)
    {
        if (batteryCut)
            return;
        deferWhileCharging(settings);
        if (!((millis() > StandByTick) || save_act || retryAdmissionB) || !txIdle())
            return;

        save_act = false;
        if (settings.mode == MODE_A)
            enterA(settings);
        else if (sleepB(settings))
        {
            PowerSettings current = settings;
            readPowerSettings(current);
            beginRestore(settings, current);
        }
    }
    else if (settings.mode == MODE_C)
    {
        if ((Sleep_Activate == ACTIVATE_OFF) && (millis() > StandByTick) && txIdle())
            sleepC(settings);
    }
}
