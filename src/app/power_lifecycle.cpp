#include <Arduino.h>
#include <WiFi.h>
#include <LibAPRSesp.h>
#include <esp_sleep.h>
#include <TinyGPS++.h>
#include <driver/gpio.h>
#include "main.h"
#include "app/tasks.h"
#include "power_lifecycle.h"
#include "power_fsm.h"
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

using fw::power::Event;
using fw::power::Machine;
using fw::power::Reason;
using fw::power::Rule;
using fw::power::State;
using fw::fsm::Outcome;

// Owned by loopTask. Maintain the settings used to cut power until restoration.
Machine machine(State::Awake, Event::Init, Reason::None, 0);
PowerSettings parkedSettings{};
bool retryAdmissionB = false;
uint32_t lastRetryAttempt = 0;
constexpr uint32_t retryMs = 1000;
bool restoreClockPending = false;
bool boardPowered = false;
uint8_t nextBoardRail = 0;
uint8_t nextPmuRail = 0;

Outcome dispatch(Event event, Reason reason = Reason::None)
{
    return machine.dispatch(event, millis(), Rule{reason});
}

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
    machine.dispatch(Event::WorkerStartResult, lastRetryAttempt,
                     Rule{tasksMissing() ? Reason::CreateFailed : Reason::None});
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

Reason restoreClock()
{
    if (!restoreClockPending)
        return Reason::None;

    const RadioRestoreGuard guard;
    if (!guard)
        return Reason::ClockBusy;

    if (machine.state() == State::RestoreA)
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
    return Reason::None;
}

Reason restoreBoardPower(const PowerSettings &current)
{
    if (boardPowered)
        return Reason::None;

    if (!RestoreBoardRails(nextBoardRail))
        return Reason::BoardRailFailed;

    {
        // A radio transaction could have started while awaiting the PMU.
        const RadioRestoreGuard guard;
        if (!guard)
            return Reason::GpioBusy;
        PowerOnGPIO(parkedSettings.control);
    }
    PowerOnDisplay(current.brightness);
    boardPowered = true;
    return Reason::None;
}

void restorePower(const PowerSettings &current)
{
    Reason reason = lowBatteryCut() ? Reason::BatteryCut : restoreClock();
    if (reason == Reason::None)
        reason = restoreBoardPower(current);
    if (reason == Reason::None && !enablePmuRails())
        reason = Reason::PmuRailFailed;
    if (reason != Reason::None)
    {
        lastRetryAttempt = millis();
        machine.dispatch(Event::RestoreResult, lastRetryAttempt, Rule{reason});
        return;
    }
    delay(100);
    sensorInit(false);

    StandByTick = millis() + (current.standbySeconds * 1000UL);
    save_mode = false;
    save_act = false;
    retryAdmissionB = false;
    if (machine.state() == State::RestoreA && taskSensorHandle)
        vTaskResume(taskSensorHandle);
    dispatch(Event::RestoreResult);
    if (machine.state() == State::Starting)
        startMissingTasks();
}

void beginRestore(Event event, const PowerSettings &current)
{
    if (dispatch(event) != Outcome::Changed)
        return;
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
    if (dispatch(Event::EnterA) != Outcome::Changed)
        return;
    parkedSettings = settings;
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

Reason sleepB(PowerSettings &settings)
{
    // Keep the existing socket/task and settings rollback order.
    const fw::settings::Pause pause;
    if (!pause)
        return Reason::PauseBusy;
    // Pause can wait for a writer. Recheck before stopping either task.
    if (!readPowerSettings(settings))
        return Reason::SettingsBusy;
    if (!settings.enabled || settings.mode != MODE_B)
        return Reason::ConfigChanged;
    if (!txIdle())
        return Reason::TxBusy;
    if (taskNetworkHandle && !networkIdle.exchange(false))
        return Reason::NetworkBusy;
    // The manual Wi-Fi button owns a suspended task. The idle claim also
    // excludes ordinary network work, which waits here only on finite delays.
    if (taskNetworkHandle && eTaskGetState(taskNetworkHandle) == eSuspended)
    {
        networkIdle = true;
        return Reason::ManualSuspend;
    }
    if (!aprsClient.stopNetworkTask(taskNetworkHandle))
    {
        networkIdle = taskNetworkHandle != nullptr;
        return Reason::SocketBusy;
    }

    parkedSettings = settings;
    dispatch(Event::EnterB);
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
    return Reason::None;
}

void sleepC(const PowerSettings &settings)
{
    const fw::settings::Pause pause;
    if (!pause)
    {
        dispatch(Event::EnterC, Reason::PauseBusy);
        return;
    }
    dispatch(Event::EnterC);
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

fw::power::Snapshot fw::power::lifecycleSnapshot()
{
    return machine.snapshot();
}

void servicePowerLifecycle()
{
    const bool batteryCut = lowBatteryCut();

    if (machine.state() == State::ParkedA)
    {
        if (batteryCut)
        {
            dispatch(Event::WakeCheckA, Reason::BatteryCut);
            return;
        }
        PowerSettings current = parkedSettings;
        const bool read = readPowerSettings(current);
        if (read && (!current.enabled || current.mode != MODE_A ||
                     controlChanged(current.control, parkedSettings.control)))
        {
            beginRestore(Event::ForceA, current);
            return;
        }

        if (millis() > timeSleep)
        {
            timeSleep = millis() + 1000;
            if (read)
                deferWhileCharging(current);
            if ((millis() > StandByTick) || save_act)
            {
                if (txIdle())
                    beginRestore(Event::WakeCheckA, current);
                else
                    dispatch(Event::WakeCheckA, Reason::TxBusy);
            }
        }
        return;
    }

    if (machine.state() == State::RestoreA || machine.state() == State::RestoreB)
    {
        if (batteryCut)
            dispatch(Event::RestoreResult, Reason::BatteryCut);
        else if (uint32_t(millis() - lastRetryAttempt) >= retryMs)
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
        if (machine.state() == State::Awake)
        {
            lastRetryAttempt = millis();
            machine.dispatch(Event::WorkersMissing, lastRetryAttempt, Rule{});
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
    {
        dispatch(Event::SleepCheck, Reason::SettingsBusy);
        return;
    }

    if (!settings.enabled || settings.mode != MODE_B)
        retryAdmissionB = false;
    if (!settings.enabled)
        return;

    if (settings.mode == MODE_A || settings.mode == MODE_B)
    {
        const Event entry = settings.mode == MODE_A ? Event::EnterA : Event::EnterB;
        if (batteryCut)
        {
            dispatch(entry, Reason::BatteryCut);
            return;
        }
        deferWhileCharging(settings);
        if (!((millis() > StandByTick) || save_act || retryAdmissionB))
            return;
        if (!txIdle())
        {
            dispatch(entry, Reason::TxBusy);
            return;
        }

        save_act = false;
        if (settings.mode == MODE_A)
            enterA(settings);
        else
        {
            const Reason reason = sleepB(settings);
            if (reason != Reason::None)
            {
                retryAdmissionB = reason != Reason::ConfigChanged;
                dispatch(Event::EnterB, reason);
                return;
            }
            PowerSettings current = settings;
            readPowerSettings(current);
            beginRestore(Event::WakeB, current);
        }
    }
    else if (settings.mode == MODE_C)
    {
        if ((Sleep_Activate == ACTIVATE_OFF) && (millis() > StandByTick))
        {
            if (txIdle())
                sleepC(settings);
            else
                dispatch(Event::EnterC, Reason::TxBusy);
        }
    }
}
