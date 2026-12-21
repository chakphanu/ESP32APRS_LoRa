#include <Arduino.h>
#include <WiFi.h>
#include <LibAPRSesp.h>
#include <esp_sleep.h>
#include <TinyGPS++.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include "main.h"
#include "app/tasks.h"
#include "power_lifecycle.h"
#include "power_fsm.h"
#include "app/power_activity.h"
#include "power_activity_internal.h"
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
#include "sensors/lifecycle.h"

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
                        fw::power::noteStandbyActivity(config.trk_slowinterval * 1000);
                }
                else
                {
                    fw::power::noteWakeActivity((config.trk_interval * 1000) + 1000);
                }
            }
            else if (config.igate_en)
            {
                if (config.igate_gps)
                {
                    fw::power::noteWakeActivity((config.igate_interval * 1000) + 1000);
                }
            }
            else if (config.digi_en)
            {
                if (config.digi_gps)
                {
                    fw::power::noteWakeActivity((config.digi_interval * 1000) + 1000);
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
    int8_t radioWakePin;
    uint8_t brightness;
};

bool readPowerSettings(PowerSettings &settings)
{
    const fw::settings::Read read;
    if (!read)
        return false;

    settings = {{config.pwr_gpio, config.pwr_active}, config.pwr_en, config.pwr_mode,
                config.pwr_sleep_interval, config.rf_dio1_gpio,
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
portMUX_TYPE machineMux = portMUX_INITIALIZER_UNLOCKED;

class MachineGuard
{
public:
    MachineGuard() { portENTER_CRITICAL(&machineMux); }
    ~MachineGuard() { portEXIT_CRITICAL(&machineMux); }
    MachineGuard(const MachineGuard &) = delete;
    MachineGuard &operator=(const MachineGuard &) = delete;
};
PowerSettings parkedSettings{};
uint32_t lastRetryAttempt = 0;
constexpr uint32_t retryMs = 1000;
bool restoreClockPending = false;
bool boardPowered = false;
uint8_t nextBoardRail = 0;
uint8_t nextPmuRail = 0;

Outcome dispatchAt(Event event, uint32_t now, Reason reason = Reason::None)
{
    // Rule is pure and there are no I/O hooks. Serialize only this mutation
    // with readers in other tasks, leaving the coordinator as sole writer.
    const MachineGuard guard;
    return machine.dispatch(event, now, Rule{reason});
}

Outcome dispatch(Event event, Reason reason = Reason::None)
{
    return dispatchAt(event, millis(), reason);
}

bool claimSleepCheck(uint32_t &nextCheck)
{
    uint32_t expected = timeSleep.load();
    const uint32_t now = millis();
    if (now <= expected)
        return false;
    nextCheck = now + 1000;
    // A tracker transmission may postpone this check from another task.
    return timeSleep.compare_exchange_strong(expected, nextCheck);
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
    dispatchAt(Event::WorkerStartResult, lastRetryAttempt,
               tasksMissing() ? Reason::CreateFailed : Reason::None);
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
        dispatchAt(Event::RestoreResult, lastRetryAttempt, reason);
        return;
    }
    delay(100);
    // Preserve cached samples throughout the parked interval. Invalidate
    // before allowing either the old or a replacement worker to access them.
    sensorInvalidate();
    fw::power::noteStandbyActivity();
    if (machine.state() == State::RestoreA && taskSensorHandle)
        fw::sensor::wake();
    dispatch(Event::RestoreResult);
    if (machine.state() == State::Starting)
        startMissingTasks();
}

void beginRestore(Event event, const PowerSettings &current)
{
    if ((event == Event::ForceA || event == Event::WakeCheckA) &&
        !fw::power::closeWakeA(millis(), event == Event::ForceA))
        return;
    if (dispatch(event) != Outcome::Changed)
        return;
    restoreClockPending = true;
    boardPowered = false;
    nextBoardRail = 0;
    nextPmuRail = 0;
    restorePower(current);
}

void deferWhileCharging()
{
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    if (PMU.isCharging())
        fw::power::noteStandbyActivity();
#endif
}

Reason revalidatePark(const PowerSettings &expected, uint32_t nextCheck)
{
    if (lowBatteryCut())
        return Reason::BatteryCut;
    deferWhileCharging();
    PowerSettings current;
    if (!readPowerSettings(current))
        return Reason::SettingsBusy;
    if (!current.enabled || current.mode != expected.mode ||
        controlChanged(current.control, expected.control) ||
        current.sleepSeconds != expected.sleepSeconds ||
        current.radioWakePin != expected.radioWakePin ||
        current.brightness != expected.brightness)
        return Reason::ConfigChanged;
    if (!txIdle())
        return Reason::TxBusy;
    // A completed tracker TX may have postponed the next sleep check even
    // when the queue is already empty by the time the worker acknowledges.
    if (timeSleep.load() != nextCheck || !fw::power::standbyDue(millis()))
        return Reason::Activity;
    return Reason::None;
}

Reason enterA(const PowerSettings &settings, fw::sensor::ParkClaim &claim, uint32_t nextCheck)
{
    const Reason reason = revalidatePark(settings, nextCheck);
    if (reason != Reason::None)
        return reason;
    if (!fw::power::tryParkA(settings.sleepSeconds * 1000UL))
        return Reason::Activity;
    // From the admission point onward, activity can wake this park.
    dispatch(Event::EnterA);
    claim.commit();
    parkedSettings = settings;
    log_d("System to save mode A %d Sec", settings.sleepSeconds);
    PowerOff(settings.control);
    disablePmuRails(false);
    setCpuFrequencyMhz(80);
    delay(100);
    return Reason::None;
}

Reason sleepB(const PowerSettings &settings, fw::sensor::ParkClaim &claim,
              TaskHandle_t parkedSensor, uint32_t nextCheck)
{
    // No settings or network claim is held while awaiting the sensor.
    const fw::settings::Pause pause;
    if (!pause)
        return Reason::PauseBusy;
    // Pause can wait for a writer. Recheck before stopping either task.
    const Reason reason = revalidatePark(settings, nextCheck);
    if (reason != Reason::None)
        return reason;
    if (taskNetworkHandle && !networkIdle.exchange(false))
        return Reason::NetworkBusy;
    // The manual Wi-Fi button owns a suspended task. The idle claim also
    // excludes ordinary network work, which waits here only on finite delays.
    if (taskNetworkHandle && eTaskGetState(taskNetworkHandle) == eSuspended)
    {
        networkIdle = true;
        return Reason::ManualSuspend;
    }
    // Final admission point: activity serialized before this check can
    // defer B. If the socket claim fails, the deadline and phase stay
    // intact, including updates that arrived during the attempt.
    if (timeSleep.load() != nextCheck || !fw::power::standbyDue(millis()))
    {
        networkIdle = taskNetworkHandle != nullptr;
        return Reason::Activity;
    }
    if (!parkedSensor || taskSensorHandle != parkedSensor || !fw::sensor::parked())
    {
        networkIdle = taskNetworkHandle != nullptr;
        return Reason::SensorBusy;
    }
    // Only this loop changes the handle and releases the park. Thus the
    // checked worker cannot leave its safe point while the network stops.
    if (!aprsClient.stopNetworkTask(taskNetworkHandle))
    {
        networkIdle = taskNetworkHandle != nullptr;
        return Reason::SocketBusy;
    }

    parkedSettings = settings;
    dispatch(Event::EnterB);
    log_d("System to light sleep Mode B %d Sec", settings.sleepSeconds);
    fw::power::noteStandbyActivity(settings.sleepSeconds * 1000UL);
    claim.commit();
    stopSensorTask(); // The admission check above guarantees deletion of the acknowledged handle.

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

void sleepC(PowerSettings &settings, uint32_t nextCheck)
{
    const fw::settings::Pause pause;
    if (!pause)
    {
        dispatch(Event::EnterC, Reason::PauseBusy);
        return;
    }
    if (!readPowerSettings(settings))
    {
        dispatch(Event::EnterC, Reason::SettingsBusy);
        return;
    }
    if (!settings.enabled || settings.mode != MODE_C)
    {
        dispatch(Event::EnterC, Reason::ConfigChanged);
        return;
    }
    if (!txIdle())
    {
        dispatch(Event::EnterC, Reason::TxBusy);
        return;
    }
    if (Sleep_Activate != ACTIVATE_OFF || timeSleep.load() != nextCheck ||
        !fw::power::standbyDue(millis()))
    {
        dispatch(Event::EnterC, Reason::Activity);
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

fw::power::Snapshot fw::power::readLifecycleSnapshot()
{
    const MachineGuard guard;
    return machine.snapshot();
}

bool fw::power::isPowerSaving()
{
    switch (machine.state())
    {
    case State::ParkedA:
    case State::SleepingB:
    case State::RestoreA:
    case State::RestoreB:
        return true;
    default:
        return false;
    }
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

        uint32_t nextCheck;
        if (claimSleepCheck(nextCheck))
        {
            if (read)
                deferWhileCharging();
            if (fw::power::wakeDueA(millis()))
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
            dispatchAt(Event::WorkersMissing, lastRetryAttempt);
        }
        if (pwr_status && uint32_t(millis() - lastRetryAttempt) >= retryMs)
            startMissingTasks();
        return;
    }

    uint32_t nextCheck;
    if (!claimSleepCheck(nextCheck))
        return;

    PowerSettings settings;
    if (!readPowerSettings(settings))
    {
        dispatch(Event::SleepCheck, Reason::SettingsBusy);
        return;
    }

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
        deferWhileCharging();
        if (!fw::power::standbyDue(millis()))
            return;
        if (!txIdle())
        {
            dispatch(entry, Reason::TxBusy);
            return;
        }

        const TaskHandle_t sensor = taskSensorHandle;
        fw::sensor::ParkClaim claim;
        if (!claim || !sensor || taskSensorHandle != sensor)
        {
            dispatch(entry, Reason::SensorBusy);
            return;
        }
        const Reason reason = settings.mode == MODE_A
                                  ? enterA(settings, claim, nextCheck)
                                  : sleepB(settings, claim, sensor, nextCheck);
        if (reason != Reason::None)
        {
            dispatch(entry, reason);
            return;
        }
        if (settings.mode == MODE_B)
        {
            PowerSettings current = settings;
            readPowerSettings(current);
            beginRestore(Event::WakeB, current);
        }
    }
    else if (settings.mode == MODE_C)
    {
        if ((Sleep_Activate == ACTIVATE_OFF) && fw::power::standbyDue(millis()))
        {
            if (txIdle())
                sleepC(settings, nextCheck);
            else
                dispatch(Event::EnterC, Reason::TxBusy);
        }
    }
}
