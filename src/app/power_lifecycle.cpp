#include <Arduino.h>
#include <WiFi.h>
#include <LibAPRSesp.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include "main.h"
#include "app/tasks.h"
#include "power_lifecycle.h"
#include "power_fsm.h"
#include "app/power_activity.h"
#include "power_activity_internal.h"
#include "board/power.h"
#include "board/adc.h"
#include "board/battery_state.h"
#include "board/power_state.h"
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "board/i2c_recovery.h"
#include "board/pmu_pins.h"
#include "board/radio_supply.h"
#include "aprs/tx.h"
#include "aprs/beacon.h"
#include "config_persistence.h"
#include "position/gnss.h"
#include "radio/rest_claim.h"
#include "network/link.h"
#include "network/mqtt_link.h"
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
        fw::position::PositionSnapshot position{};
        // Busy defers this activity decision to the next service pass. A
        // placeholder or aged SAT/HDOP or speed is no reading: not moving.
        const auto &fix = position.value;
        if (fw::gnss::capturePosition(position) == fw::data::ReadStatus::Ok &&
            fix.qualityValid && fix.quality.satellites > 3 && fix.quality.hdop() < 5 &&
            fix.motionValid && fix.speedKmh() > 10)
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
                config.pwr_sleep_interval, config.rf.dio1_gpio,
                config.disp_brightness};
    return true;
}

using fw::power::Event;
using fw::power::Machine;
using fw::power::Reason;
using fw::power::Rule;
using fw::power::State;
using fw::fsm::Outcome;
using fw::radio::RestClaim;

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
// The radios wait for this many failed restores in a row and then go on in any case: a
// device must not stay silent for a rail that may not even be theirs.
constexpr uint8_t restoresBeforeRadio = 5;
uint8_t failedRestores = 0;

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
    return !pwr_status && fw::board::batterySnapshot().voltage < 3.3F;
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

bool disablePmuRails(bool disableGnss, bool deepSleep = false, bool keepRadio = false)
{
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 0);
    if (!lease)
        return false;
    using Pmu = decltype(PMU);
    static constexpr bool (Pmu::*rails[])() = {
        &Pmu::disableDC5, &Pmu::disableALDO1, &Pmu::disableALDO3, &Pmu::disableBLDO2,
        &Pmu::disableALDO2, &Pmu::disableALDO4, &Pmu::disableBLDO1, &Pmu::disableDC3
    };
    bool success = true;
    for (auto rail : rails)
    {
        if ((rail == &Pmu::disableALDO3 && !deepSleep) ||
            (rail == &Pmu::disableALDO4 && !disableGnss) ||
            (rail == &Pmu::disableALDO2 && keepRadio))
            continue;
        const bool disabled = (PMU.*rail)();
        // A failed write may still have reached the chip.
        if (rail == &Pmu::disableALDO1)
            fw::board::noteDisplayRailOff();
        if (!disabled)
        {
            success = false;
            // Once the radio sleeps, finish every remaining rail attempt.
            if (!deepSleep)
                break;
        }
    }
    return success;
#else
    (void)disableGnss;
    (void)deepSleep;
    (void)keepRadio;
    return true;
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
    if (nextPmuRail == sizeof(rails) / sizeof(rails[0]))
        return true;
    const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 0);
    if (!lease)
        return false;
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
        // Not for radios that never stopped: a long transmit holds the restore up, too.
        if (reason != Reason::BatteryCut && APRS_radioResting() && ++failedRestores == restoresBeforeRadio)
        {
            log_e("Power restore keeps failing, the radios go on");
            APRS_resume(); // Without a supply their setup fails, is reported and repeated.
        }
        return;
    }
    delay(100);
    APRS_resume();
    fw::board::verifyI2cAfterSettle();
    if (!fw::bus::resumeI2c())
    {
        lastRetryAttempt = millis();
        dispatchAt(Event::RestoreResult, lastRetryAttempt, Reason::I2cResumeFailed);
        return;
    }
    fw::board::restoreI2cDevices();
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

void beginRestore(Event event, const PowerSettings &current, Reason reason = Reason::None)
{
    if ((event == Event::ForceA || event == Event::WakeCheckA) &&
        !fw::power::closeWakeA(millis(), event == Event::ForceA))
        return;
    if (dispatch(event, reason) != Outcome::Changed)
        return;
    if (reason != Reason::None)
        log_e("Power cut failed, restoring rails");
    boardPowered = false;
    nextBoardRail = 0;
    nextPmuRail = 0;
    failedRestores = 0;
    fw::board::verifyI2cAfterWake();
    restorePower(current);
}

Reason checkPmu(bool checkCharging)
{
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    bool charging = false;
    {
        if (!fw::board::pmuOnline())
            return Reason::PmuUnavailable;
        const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 0);
        if (!lease)
            return Reason::PmuUnavailable;
        // isCharging() collapses a failed STATUS2 read to false.
        // Only a valid register value can authorize a power transition.
        const int status = PMU.readRegister(XPOWERS_AXP2101_STATUS2);
        if (status < 0)
            return Reason::PmuUnavailable;
        charging = checkCharging && (status >> 5) == 0x01;
    }
    if (charging)
    {
        fw::power::noteStandbyActivity();
        return Reason::Activity;
    }
#elif defined(NAWS4)
    // Only an explicit GPIO-only boot fallback or a prepared PMU can
    // admit a rail transition.
    if (!fw::board::powerControlReady())
        return Reason::PmuUnavailable;
    if (fw::board::pmuOnline())
    {
        const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 0);
        if (!lease)
            return Reason::PmuUnavailable;
    }
    (void)checkCharging;
#else
    (void)checkCharging;
#endif
    return Reason::None;
}

Reason revalidatePowerSettings(const PowerSettings &expected)
{
    PowerSettings current;
    if (!readPowerSettings(current))
        return Reason::SettingsBusy;
    if (!current.enabled || current.mode != expected.mode ||
        controlChanged(current.control, expected.control) ||
        current.sleepSeconds != expected.sleepSeconds ||
        current.radioWakePin != expected.radioWakePin ||
        current.brightness != expected.brightness)
        return Reason::ConfigChanged;
    return Reason::None;
}

Reason revalidatePark(const PowerSettings &expected, uint32_t nextCheck)
{
    if (lowBatteryCut())
        return Reason::BatteryCut;
    const Reason pmu = checkPmu(true);
    if (pmu != Reason::None)
        return pmu;
    // The TX queue lock can wait. Snapshot settings only after returning it.
    if (!txIdle())
        return Reason::TxBusy;
    const Reason settings = revalidatePowerSettings(expected);
    if (settings != Reason::None)
        return settings;
    // A completed tracker TX may have postponed the next sleep check even
    // when the queue is already empty by the time the worker acknowledges.
    if (timeSleep.load() != nextCheck || !fw::power::standbyDue(millis()))
        return Reason::Activity;
    return Reason::None;
}

// The last question before a deep sleep. A packet may have been queued since the first
// look at the queue, but none can start now.
Reason restRadio(RestClaim &rest)
{
    if (!rest.ask(RadioRest::Asleep))
        return Reason::RadioBusy;
    return txIdle() ? Reason::None : Reason::TxBusy;
}

Reason enterA(const PowerSettings &settings, fw::sensor::ParkClaim &claim, uint32_t nextCheck)
{
    fw::bus::I2cPause pause;
    if (!pause)
        return Reason::I2cBusy;
    // A radio in use keeps its supply and goes on: it receives, and a packet is sent at
    // once. Both wake the system.
    using fw::board::RadioSupply;
    const RadioSupply supply = fw::board::radioSupply(settings.control.gpio);
    const bool keepRadio = APRS_radioInUse();
    const bool cutRadio = supply != RadioSupply::None && !keepRadio;
    RestClaim rest;
    if (cutRadio && !rest.ask(RadioRest::Asleep))
        return Reason::RadioBusy;
    const Reason reason = revalidatePark(settings, nextCheck);
    if (reason != Reason::None)
        return reason;
    if (!fw::power::tryParkA(settings.sleepSeconds * 1000UL))
        return Reason::Activity;
    // From the admission point onward, activity can wake this park.
    dispatch(Event::EnterA);
    claim.commit();
    pause.commit();
    parkedSettings = settings;
    log_d("System to save mode A %d Sec", settings.sleepSeconds);
    PowerControl control = settings.control;
    if (supply == RadioSupply::ControlPin && keepRadio)
        control.gpio = -1;
    if (!(cutRadio ? fw::board::tryPowerOff(control, rest)
                   : fw::board::tryPowerOff(control, RestClaim::unasked())))
        return Reason::BoardRailFailed;
    rest.commit();
    if (!disablePmuRails(false, false, supply == RadioSupply::PmuRail && keepRadio))
        return Reason::PmuRailFailed;
    setCpuFrequencyMhz(80);
    restoreClockPending = true;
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
    fw::bus::I2cPause i2cPause;
    if (!i2cPause)
        return Reason::I2cBusy;
    if (taskNetworkHandle && !networkIdle.exchange(false))
        return Reason::NetworkBusy;
    // The manual Wi-Fi button owns a suspended task. The idle claim also
    // excludes ordinary network work, which waits here only on finite delays.
    if (taskNetworkHandle && eTaskGetState(taskNetworkHandle) == eSuspended)
    {
        networkIdle = true;
        return Reason::ManualSuspend;
    }
    if (!parkedSensor || taskSensorHandle != parkedSensor || !fw::sensor::parked())
    {
        networkIdle = taskNetworkHandle != nullptr;
        return Reason::SensorBusy;
    }
    // Final admission check follows the network claim and TX wait.
    // Only this loop changes the handles or releases their safe points.
    const Reason reason = revalidatePark(settings, nextCheck);
    if (reason != Reason::None)
    {
        networkIdle = taskNetworkHandle != nullptr;
        return reason;
    }
    // A successful socket claim commits the stop. A failed claim preserves
    // the existing phase and deadline, including newer activity.
    if (!aprsClient.stopNetworkTask(taskNetworkHandle))
    {
        networkIdle = taskNetworkHandle != nullptr;
        return Reason::SocketBusy;
    }
#ifdef MQTT
    fw::network::mqttLink.parked();
#endif

    parkedSettings = settings;
    dispatch(Event::EnterB);
    log_d("System to light sleep Mode B %d Sec", settings.sleepSeconds);
    fw::power::noteStandbyActivity(settings.sleepSeconds * 1000UL);
    claim.commit();
    i2cPause.commit();
    stopSensorTask(); // The admission check above guarantees deletion of the acknowledged handle.

    if (!fw::board::tryPowerOff(settings.control, RestClaim::unasked()))
        return Reason::BoardRailFailed;
    WiFi.disconnect(true);
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    setCpuFrequencyMhz(80);
    restoreClockPending = true;
#ifdef __XTENSA__
#if SOC_PM_SUPPORT_RTC_SLOW_MEM_PD
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_ON);
#endif
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
#endif
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    if (!disablePmuRails(true))
        return Reason::PmuRailFailed;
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
    // Maintenance can read the battery before the sensor task is recreated.
    fw::board::invalidateAdcAfterSleep();
    return Reason::None;
}

Reason sleepC(const PowerSettings &settings, uint32_t nextCheck)
{
    fw::sensor::ParkClaim claim;
    if (taskSensorHandle && !claim)
        return Reason::SensorBusy;
    const fw::settings::Pause pause;
    if (!pause)
        return Reason::PauseBusy;
    fw::bus::I2cPause i2cPause;
    if (!i2cPause)
        return Reason::I2cBusy;
    const Reason pmu = checkPmu(false);
    if (pmu != Reason::None)
        return pmu;
    if (!txIdle())
        return Reason::TxBusy;
    const Reason current = revalidatePowerSettings(settings);
    if (current != Reason::None)
        return current;
    const auto putOff = [&] {
        return Sleep_Activate != ACTIVATE_OFF || timeSleep.load() != nextCheck ||
               !fw::power::standbyDue(millis());
    };
    // Before the rest, which may cost a failed radio its frame, and once more after it.
    if (putOff())
        return Reason::Activity;
    RestClaim rest;
    const Reason radio = restRadio(rest);
    if (radio != Reason::None)
        return radio;
    if (putOff())
        return Reason::Activity;

    claim.commit();
    i2cPause.commit();
    parkedSettings = settings;
    log_d("System to SLEEP Mode %d Sec", settings.sleepSeconds);
    if (!fw::board::tryPowerOff(settings.control, rest))
        return Reason::BoardRailFailed; // The radios still have their supply and go on.
    rest.commit();
    dispatch(Event::EnterC);
    if (!disablePmuRails(true, true))
    {
        log_e("Deep sleep PMU rail operation failed");
        dispatch(Event::EnterC, Reason::PmuRailFailed);
    }
    delay(100);
#ifdef __XTENSA__
    esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW);
#else
    esp_deep_sleep_enable_gpio_wakeup((1 << 9), ESP_GPIO_WAKEUP_GPIO_LOW);
#endif
    esp_sleep_enable_timer_wakeup((uint64_t)settings.sleepSeconds * uS_TO_S_FACTOR);
    esp_deep_sleep_start();
    return Reason::None;
}

#ifndef BUOY
class ShutdownPause
{
public:
    ShutdownPause() { fw::settings::pauseForShutdown(); }
    ~ShutdownPause() { fw::settings::resume(); }
    ShutdownPause(const ShutdownPause &) = delete;
    ShutdownPause &operator=(const ShutdownPause &) = delete;
};

Reason revalidateShutdown(const PowerSettings &expected, unsigned long deadline, uint32_t nextCheck,
                          RestClaim &rest)
{
    const Reason pmu = checkPmu(false);
    if (pmu != Reason::None)
        return pmu;
    if (!txIdle())
        return Reason::TxBusy;
    PowerSettings current;
    if (!readPowerSettings(current))
        return Reason::SettingsBusy;
    if (controlChanged(current.control, expected.control) || current.mode != expected.mode ||
        current.enabled != expected.enabled)
        return Reason::ConfigChanged;
    const auto putOff = [&] {
        return timeSleep.load() != nextCheck || !fw::power::shutdownActivityUnchanged(deadline);
    };
    // As in sleepC().
    if (putOff())
        return Reason::Activity;
    const Reason radio = restRadio(rest);
    if (radio != Reason::None)
        return radio;
    return putOff() ? Reason::Activity : Reason::None;
}

Reason finishShutdown(const PowerSettings &settings, RestClaim &rest)
{
    if (!fw::board::tryPowerOff(settings.control, rest))
        return Reason::BoardRailFailed; // The radios still have their supply and go on.
    rest.commit();
    dispatch(Event::Shutdown);
    esp_deep_sleep_start();
    return Reason::None;
}

Reason shutdownButton(const PowerSettings &settings, unsigned long deadline, uint32_t nextCheck)
{
    // Preserve the button's existing wait for saves before closing admission.
    const ShutdownPause pause;
    RestClaim rest;
    if (machine.state() == State::ParkedA)
    {
        // The same loop already owns the gate and the acknowledged sensor.
        if (controlChanged(settings.control, parkedSettings.control))
            return Reason::ConfigChanged;
        const Reason reason = revalidateShutdown(settings, deadline, nextCheck, rest);
        if (reason != Reason::None)
            return reason;
        return finishShutdown(settings, rest);
    }

    fw::sensor::ParkClaim claim;
    if (taskSensorHandle && !claim)
        return Reason::SensorBusy;
    fw::bus::I2cPause i2cPause;
    if (!i2cPause)
        return Reason::I2cBusy;
    const Reason reason = revalidateShutdown(settings, deadline, nextCheck, rest);
    if (reason != Reason::None)
        return reason;
    claim.commit();
    i2cPause.commit();
    parkedSettings = settings;
    return finishShutdown(settings, rest);
}
#endif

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

#ifndef BUOY
bool shutdownFromButton()
{
    if (machine.state() != State::Awake && machine.state() != State::Starting &&
        machine.state() != State::ParkedA)
        return false;
    PowerSettings settings;
    if (!readPowerSettings(settings))
    {
        dispatch(Event::Shutdown, Reason::SettingsBusy);
        fw::power::noteActivity();
        return false;
    }

    const Reason reason = shutdownButton(settings, fw::power::standbyDeadline(), timeSleep.load());
    if (reason == Reason::BoardRailFailed)
        beginRestore(machine.state() == State::ParkedA ? Event::ForceA : Event::Shutdown, settings, reason);
    else if (reason != Reason::None)
    {
        dispatch(Event::Shutdown, reason);
        fw::power::noteActivity();
    }
    return reason == Reason::None;
}
#endif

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
        // A radio that was switched on meanwhile needs its supply, and its packets wait.
        if ((read && (!current.enabled || current.mode != MODE_A ||
                      controlChanged(current.control, parkedSettings.control))) ||
            (APRS_radioResting() && APRS_radioInUse()))
        {
            beginRestore(Event::ForceA, current);
            return;
        }

        uint32_t nextCheck;
        if (claimSleepCheck(nextCheck))
        {
            if (read)
                checkPmu(true);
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
        const Reason pmu = checkPmu(true);
        if (pmu != Reason::None)
        {
            if (pmu != Reason::Activity)
                dispatch(entry, pmu);
            return;
        }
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
        if (machine.state() == State::SleepingB ||
            (machine.state() == State::ParkedA && reason != Reason::None))
        {
            PowerSettings current = settings;
            readPowerSettings(current);
            beginRestore(settings.mode == MODE_B ? Event::WakeB : Event::ForceA, current, reason);
        }
        else if (reason != Reason::None)
            dispatch(entry, reason);
    }
    else if (settings.mode == MODE_C)
    {
        if ((Sleep_Activate == ACTIVATE_OFF) && fw::power::standbyDue(millis()))
        {
            if (txIdle())
            {
                const Reason reason = sleepC(settings, nextCheck);
                if (reason == Reason::BoardRailFailed)
                    beginRestore(Event::EnterC, settings, reason);
                else if (reason != Reason::None)
                    dispatch(Event::EnterC, reason);
            }
            else
                dispatch(Event::EnterC, Reason::TxBusy);
        }
    }
}
