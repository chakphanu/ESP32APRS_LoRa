#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <string>
#include <vector>
#include <thread>
#include <utility>
#include <condition_variable>

#include "Arduino.h"
#include "main.h"
#include "app/tasks.h"
#include "app/power_lifecycle.h"
#include "app/power_activity.h"
#include "app/power_activity_internal.h"
#ifdef POWER_FSM_TEST
#include "app/power_fsm.h"
#endif
#include "app/input.h"
#include "board/power_state.h"
#include "board/adc.h"
#include "board/power.h"
#include "board/pmu.h"
#include "board/profile.h"
#include "app/statistics.h"
#include "app/firmware_update.h"
#include "board/pmu_bus.h"
#include "radio/rest_claim.h"
#include "config_persistence.h"
#include "radio/setup.h"
#include "config/standby_delay.h"
#include "LibAPRSesp.h"
#include "WiFi.h"
#include "position/gnss.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "aprs/tx.h"
#include "aprs/beacon.h"
#include "network/wifi.h"
#include "network/link.h"
#include "parse_aprs.h"
#include "sensor.h"
#include "sensors/lifecycle.h"
#include "display/runtime.h"

Settings config;
uint32_t now = 2000;
bool pwr_status = true;
// A computer sends start of frame packets to the USB port of the chip.
bool usbPlugged = false;
bool usb_serial_jtag_is_connected(void) { return usbPlugged; }
// The first ESP32 has no such port: its board has a UART bridge.
#if SOC_USB_SERIAL_JTAG_SUPPORTED
constexpr bool chipUsbPort = true;
#else
constexpr bool chipUsbPort = false;
#endif
float VBat = 4.0F, TempNTC = 0;
bool VBat_Flag = false;
bool readAllowed = true, readHeld = false;
bool radioHalBusy = false, fifoBusy = false, rf2Active = false;
bool restoreGuardHeld = false;
bool contendAfterRail = false;
bool simulateBoardRails = false, contendAfterBoardRails = false;
int failedBoardRail = -1;
unsigned SB_SPEED = 0;
std::atomic<bool> networkIdle{false};
std::atomic<bool> manualWiFi{true};
bool pageWanted = false, gps_mode = false;
uint8_t curTab = 0;
char EVENT_TX_POSITION = 0;
uint16_t tx_interval = 0;
int buttonReadsRemaining = 0;

FakeWiFi WiFi;
static fw::position::PositionSnapshot gpsSnapshot{};
static fw::data::ReadStatus gpsStatus = fw::data::ReadStatus::Empty;
static unsigned gpsCopies = 0;
fw::data::ReadStatus fw::gnss::capturePosition(fw::position::PositionSnapshot &out)
{
    assert(!readHeld && !activityLocked);
    ++gpsCopies;
    if (gpsStatus == fw::data::ReadStatus::Ok)
        out = gpsSnapshot;
    return gpsStatus;
}
FakePMU PMU;
ParseAPRS aprsParse;
using fw::network::aprsClient;
std::string input, output;
bool online = false, accept = true, shortWrite = false, busy = false;
int attempts = 0;
size_t budget = SIZE_MAX;

enum class Event
{
    NetworkCreate, SensorCreate, NetworkFail, SensorFail, NetworkDelete, SensorDelete,
    SensorPark, SensorResume, Init, UnpoweredSensor,
    PowerOn, PowerOff, Cpu, Pause, PauseDenied, Unpause, WiFiOff,
    Rail, RailAttempt, ControlOn, ControlOff, LightSleep, DeepSleep, RadioRests, RadioGoesOn, TimerWake, GpioWake, RadioWake, PinBack,
    RestoreGuardTry, RestoreGuardAcquire, RestoreGuardRelease, DisplayDark, DisplayDarkForGood, BoardRailAttempt, SensorInvalidate,
    GateClose, GateOpen, GateDenied, PmuLease, PmuRelease, PmuDenied, VerifyBus, VerifySettledBus, RestoreDevices, DisplayRailOff
};
struct Entry { Event event; unsigned value; uint32_t at; };
std::vector<Entry> trace;
bool fullTrace = false;
bool wakeNeedsAdcRefresh = false;
bool staleAdcPinSetup = false;
void record(Event event, unsigned value = 0)
{
    assert(!readHeld && !activityLocked);
    staleAdcPinSetup |= wakeNeedsAdcRefresh;
    trace.push_back({event, value, now});
    if (fullTrace)
        std::printf("TRACE %u %u %u\n", static_cast<unsigned>(event), value, now);
}

int count(Event event)
{
    return std::count_if(trace.begin(), trace.end(),
                         [event](const Entry &entry) { return entry.event == event; });
}

void check(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

#ifdef POWER_FSM_TEST
fw::power::Snapshot powerSnapshotForTest()
{
#ifdef POWER_STATUS_TEST
    return fw::power::readLifecycleSnapshot();
#else
    return fw::power::lifecycleSnapshot();
#endif
}
void checkSnapshot(fw::power::State state, fw::power::Event event, fw::power::Reason reason,
                   fw::fsm::Outcome outcome, uint16_t retries)
{
    const auto snap = powerSnapshotForTest();
    check(snap.state == state, "Unexpected FSM state");
    check(snap.lastEvent == event && snap.reason == reason, "Unexpected FSM event/reason");
    check(snap.lastOutcome == outcome && snap.retryCount == retries, "Unexpected FSM outcome/retries");
}

#define CHECK_POWER(state, event, reason, outcome, retries) \
    checkSnapshot(fw::power::State::state, fw::power::Event::event, fw::power::Reason::reason, \
                  fw::fsm::Outcome::outcome, retries)
#else
#define CHECK_POWER(state, event, reason, outcome, retries) ((void)0)
#endif

void ordered(std::initializer_list<Event> events)
{
    auto it = trace.begin();
    for (auto event : events)
    {
        it = std::find_if(it, trace.end(), [event](const Entry &entry) { return entry.event == event; });
        check(it != trace.end(), "Missing required event or event out of order");
        ++it;
    }
}

struct Worker
{
    bool sensor;
    bool alive = true;
    bool parked = false;
};
std::deque<Worker> workers;
Worker failedWorker{false};
Worker aprsWorker{false}, pollWorker{false};
Worker serialWorker{false}, gpsWorker{false};
bool failSerial = false, failGps = false;
unsigned serialAttempts = 0, gpsAttempts = 0;
TaskHandle_t gpsHandle = nullptr;
bool failAprs = false, failPoll = false;
unsigned aprsAttempts = 0, pollAttempts = 0;
bool failSensor = false, failNetwork = false;
bool pauseAllowed = true, pauseHeld = false, shutdownPause = false;
bool gateAllowed = true, gateHeld = false, gateCommitted = false;
bool pmuAllowed = true, pmuHeld = false;
bool pmuOnline = true, boardOffAllowed = true, resumeAllowed = true;
bool powerControlReady = true;
void (*onGateClose)() = nullptr;

class TwoWire {};
TwoWire fakeWire;
namespace fw::bus {
I2cPause::I2cPause()
{
    assert(!pmuHeld && !readHeld && !restoreGuardHeld);
    if (!gateAllowed || gateHeld)
    {
        status_ = I2cStatus::Busy;
        record(::Event::GateDenied);
        return;
    }
    status_ = I2cStatus::Ready;
    rollback_ = gateHeld = true;
    record(::Event::GateClose);
    if (onGateClose)
        onGateClose();
}
I2cPause::~I2cPause()
{
    if (rollback_)
    {
        assert(gateHeld && !gateCommitted && !pmuHeld);
        gateHeld = false;
        record(::Event::GateOpen);
    }
}
void I2cPause::commit()
{
    assert(gateHeld && rollback_);
    gateCommitted = true;
    rollback_ = false;
}
bool resumeI2c()
{
    assert(gateHeld && gateCommitted && !pmuHeld && !restoreGuardHeld);
    if (!resumeAllowed)
        return false;
    gateCommitted = gateHeld = false;
    record(::Event::GateOpen);
    return true;
}
I2cLease::I2cLease(int, uint32_t, Access access)
{
    assert(!pmuHeld && !restoreGuardHeld && !readHeld);
    if (!pmuAllowed || (gateHeld && access != Access::Power))
    {
        status_ = I2cStatus::Busy;
        record(::Event::PmuDenied);
        return;
    }
    status_ = I2cStatus::Ready;
    pmuHeld = true;
    record(::Event::PmuLease);
}
I2cLease::~I2cLease()
{
    if (status_ == I2cStatus::Ready)
    {
        assert(pmuHeld);
        pmuHeld = false;
        record(::Event::PmuRelease);
    }
}
TwoWire *I2cLease::wire() const { return status_ == I2cStatus::Ready ? &fakeWire : nullptr; }
I2cLease I2cDevice::acquire(uint32_t ms) const
{
    return I2cLease(controller_, ms, mapping_ == Mapping::Power
        ? I2cLease::Access::Power : I2cLease::Access::Ordinary);
}
I2cVendorLease::I2cVendorLease(I2cDevice device, uint32_t ms)
    : lease_(device.acquire(ms)), address_(device.address_) {}
}
#if FW_HAS_AXP2101
fw::bus::I2cDevice fw::board::pmuDevice() { return fw::bus::I2cDevice::power(1, 0x34); }
bool fw::board::pmuOnline() { return ::pmuOnline; }
#elif defined(NAWS4)
fw::bus::I2cDevice fw::board::pmuDevice() { return fw::bus::I2cDevice::power(0, 0x30); }
bool fw::board::pmuOnline() { return ::pmuOnline; }
bool fw::board::powerControlReady() { return ::powerControlReady; }
#endif
namespace fw::board {
void verifyI2cAfterWake() { assert(gateHeld && !pmuHeld && !pauseHeld && !restoreGuardHeld); record(::Event::VerifyBus); }
void verifyI2cAfterSettle() { assert(gateHeld && !pmuHeld && !restoreGuardHeld); record(::Event::VerifySettledBus); }
void noteDisplayPowerOff() { assert(gateHeld && pmuHeld); record(::Event::DisplayRailOff); }
void restoreI2cDevices() { assert(!gateHeld && !pmuHeld && !restoreGuardHeld); record(::Event::RestoreDevices); }
}

bool pendingInet = false;
RestAnswer radioAnswer = RestAnswer::Resting;
bool radioRests = false, radioInUse = false;
RadioRest restLevel = RadioRest::None; // Of the last rest.
unsigned errorLogs = 0;
void countError() { ++errorLogs; }
bool controlOff = false; // GPIO40, which is the supply of the radio on the T-Beam 1W only.
// What the schematics say, by the numbers of the mock: DC5, ALDO1, ALDO3, BLDO2, ALDO2,
// ALDO4, BLDO1, DC3.
constexpr unsigned rail(unsigned number) { return 1u << number; }
#if defined(T_BEAM_S3_SUPREME)
constexpr unsigned radioRail = rail(2), gnssRail = rail(5), usedRails = 0xff;
#elif defined(TTGO_T_Beam_V1_2)
constexpr unsigned radioRail = rail(4), gnssRail = rail(2), usedRails = rail(0) | rail(2) | rail(4) | rail(7);
#elif defined(T_BEAM_S3_BPF)
constexpr unsigned radioRail = 0, gnssRail = rail(5), usedRails = 0xff & ~rail(6);
#else
constexpr unsigned radioRail = 0, gnssRail = 0, usedRails = 0;
#endif
constexpr unsigned idleRails = 0xff & ~usedRails; // Nobody touches them.
#ifdef T_BEAM_S3_BPF
constexpr unsigned headerRail = rail(2); // Only a deep sleep cuts it.
#else
constexpr unsigned headerRail = 0;
#endif
constexpr int railCount = __builtin_popcount(usedRails);
constexpr int anyRail = 0; // One that every board with a PMU has, and that feeds no radio.
#ifdef T_BEAM_S3_1W
constexpr bool standbyCutsRadio = true;
#else
constexpr bool standbyCutsRadio = radioRail != 0;
#endif

bool radioSupplied()
{
#ifdef T_BEAM_S3_1W
    return !controlOff;
#else
    return (PMU.rails & radioRail) == radioRail;
#endif
}
void (*onRadioRest)() = nullptr;
int lightResult = 0;
unsigned cpu = 160;
uint64_t wakeUs;
void (*onLightReturn)() = nullptr;
void (*onPause)() = nullptr;

void taskNetwork(void *) {}
void taskSensor(void *) {}
void taskAPRS(void *) {}
struct OnePoll {};
thread_local unsigned pollIterations = 0;
bool pollResult = true;
unsigned pollCalls = 0;
void (*onPollResult)() = nullptr;
void (*onTxIdle)() = nullptr;
void (*onNetworkState)() = nullptr;
void (*onSensorPark)() = nullptr;
void (*onParkWait)() = nullptr;
unsigned sensorBusyTicks = 0;
bool inRadioPoll = false;
void (*onDelay)() = nullptr;
void fw::radio::followSettings() {} // see tests/radio_setup
bool APRS_poll()
{
    assert(!activityLocked);
    ++pollCalls;
    if (onPollResult)
        onPollResult();
    return pollResult;
}
void vTaskDelay(unsigned long ticks)
{
    assert(!activityLocked);
    if (inRadioPoll)
    {
        if (pollIterations++ != 0)
            throw OnePoll{};
        return;
    }

    // Execute the production worker's ACK at the simulated safe point.
    assert(!readHeld && (!pauseHeld || shutdownPause) && !restoreGuardHeld && !pmuHeld);
    now += ticks;
    if (onParkWait)
    {
        const auto hook = onParkWait;
        onParkWait = nullptr;
        hook();
    }
    if (sensorBusyTicks)
    {
        --sensorBusyTicks;
        if (sensorBusyTicks)
            return;
    }
    if (fw::sensor::acknowledgePark())
    {
        assert(taskSensorHandle && !taskSensorHandle->parked);
        taskSensorHandle->parked = true;
        record(Event::SensorPark);
    }
}
void receiveRadio()
{
    pollIterations = 0;
    inRadioPoll = true;
    const auto before = pollCalls;
    try { taskAPRSPoll(nullptr); }
    catch (const OnePoll &) {}
    inRadioPoll = false;
    check(pollCalls == before + 1, "Expected one real radio poll iteration");
}
void taskSerial(void *) {}
bool gnssEnsureTask()
{
    assert(!readHeld && !gateHeld && taskAPRSPollHandle && config.gnss_enable);
    if (!gpsHandle)
    {
        ++gpsAttempts;
        if (!failGps)
            gpsHandle = &gpsWorker;
    }
    return gpsHandle != nullptr;
}
void defaultConfig(Settings &) {}
namespace fw::signed_at { bool forgetKey() { return true; } enum class Switched : uint8_t { Ok }; Switched setMode(CommandMode, bool) { return Switched::Ok; } }
void LED_Status(uint8_t, uint8_t, uint8_t) {}
void pinMode(int, int) {}
void ledcWrite(int, uint32_t) {}
constexpr int radioPin = 14, buttonPin = 9;
constexpr int pmuPin = fw::board::profile.pmu.irq;
// What the chip does with a pin. A level interrupt that is on would never end.
struct PinSetup { bool interrupt; int type; bool wakes; };
PinSetup radioSetup{true, GPIO_INTR_POSEDGE, false};
[[maybe_unused]] bool pmuWakes = false, radioPinHigh = false, pmuEvent = false, pmuPinStuck = false, frameInSleep = false;
int digitalRead(int pin)
{
    if (pin == radioPin)
        return radioPinHigh;
    if (pmuPin >= 0 && pin == pmuPin)
        return pmuEvent || pmuPinStuck ? LOW : HIGH;
    if (buttonReadsRemaining > 0)
    {
        --buttonReadsRemaining;
        return LOW;
    }
    return HIGH;
}
void msgBox(String) {}
void selectDisplayPage() { pageWanted = true; }
bool pressDisplayButton() { return std::exchange(pageWanted, true); }
bool fw::settings::editsAvailable() { return true; }
void fw::settings::service() {}
void fw::settings::pauseForShutdown()
{
    assert(!pauseHeld && !readHeld && !pmuHeld);
    pauseHeld = shutdownPause = true;
    record(Event::Pause);
    if (onPause)
        onPause();
}
bool fw::settings::resume()
{
    assert(pauseHeld && shutdownPause);
    pauseHeld = shutdownPause = false;
    record(Event::Unpause);
    return true;
}

void pressButton(int reads)
{
#ifndef BUOY
    buttonReadsRemaining = reads;
    for (int count = 0; count <= reads; ++count)
        serviceInput();
#else
    (void)reads;
#endif
}

int live(bool sensor)
{
    return std::count_if(workers.begin(), workers.end(),
                         [sensor](const Worker &worker) { return worker.sensor == sensor && worker.alive; });
}

bool railsReady() { return pwr_status && PMU.rails == 0xff; }

int xTaskCreatePinnedToCore(void (*fn)(void *), const char *, int stack, void *arg,
                           int priority, TaskHandle_t *out, int core)
{
    assert(!restoreGuardHeld && !gateHeld && !pmuHeld);
    if (fn == taskSerial)
    {
        assert(!readHeld && !*out && taskAPRSPollHandle && config.ext_tnc_enable);
        assert(stack == STACK_TASK_SERIAL && !arg && priority == 6 && core == 0);
        ++serialAttempts;
        *out = failSerial ? &failedWorker : &serialWorker;
        return failSerial ? 0 : pdPASS;
    }
    if (fn == taskAPRS || fn == taskAPRSPoll)
    {
        const bool poll = fn == taskAPRSPoll;
        assert(!*out && !arg && core == 0 && priority == (poll ? 3 : 2));
        assert(stack == (poll ? STACK_TASK_APRSPOLL : STACK_TASK_APRS));
        if (poll)
            assert(taskAPRSHandle == &aprsWorker);
        ++(poll ? pollAttempts : aprsAttempts);
        if (poll ? failPoll : failAprs)
        {
            *out = &failedWorker;
            return 0;
        }
        *out = poll ? &pollWorker : &aprsWorker;
        return pdPASS;
    }
    const bool sensor = fn == taskSensor;
    assert(sensor || fn == taskNetwork);
    assert(!arg && stack == (sensor ? STACK_TASK_SENSOR : STACK_TASK_NETWORK));
#ifdef __XTENSA__
    assert(core == 1 && priority == (sensor ? 1 : 0));
#else
    assert(core == 0 && priority == (sensor ? 4 : 1));
#endif
    assert(!*out);
    if (!sensor) assert(!networkIdle);
    if (sensor ? failSensor : failNetwork)
    {
        *out = &failedWorker; // Model a failed creation leaving an unusable handle.
        record(sensor ? Event::SensorFail : Event::NetworkFail);
        return 0;
    }
    workers.push_back(Worker{sensor});
    *out = &workers.back();
    record(sensor ? Event::SensorCreate : Event::NetworkCreate);
    // A newly scheduled worker may run immediately.
    if (sensor && !railsReady()) record(Event::UnpoweredSensor);
    if (sensor)
        record(Event::Init, true);
    else
        networkIdle = true;
    return pdPASS;
}
void vTaskDelete(TaskHandle_t h)
{
    assert(h && h->alive);
    if (h->sensor)
        assert(fw::sensor::parked() && h->parked);
    h->alive = false;
    record(h->sensor ? Event::SensorDelete : Event::NetworkDelete);
    if (!h->sensor) networkIdle = false;
}
void vTaskSuspend(TaskHandle_t h)
{
    assert(h && h->alive);
    h->parked = true;
    assert(!h->sensor);
}
void vTaskResume(TaskHandle_t h)
{
    assert(h && h->alive);
    assert(!restoreGuardHeld);
    h->parked = false;
    assert(!h->sensor);
}
eTaskState eTaskGetState(TaskHandle_t h)
{
    assert(h && h->alive);
    assert(!h->sensor && !networkIdle && pauseHeld);
    if (onNetworkState) onNetworkState();
    return h->parked ? eSuspended : eBlocked;
}
namespace fw::sensor {
void withdrawSnapshots()
{
    assert(!taskSensorHandle && parked());
}
}

void sensorInvalidate()
{
    assert(!gateHeld && !pmuHeld && (!taskSensorHandle || fw::sensor::parked()));
    record(Event::SensorInvalidate);
}

// Allow the simulated worker to observe a cancellation or wake on its next
// scheduling opportunity. Use the real protocol and record worker-side init.
void servicePower()
{
    servicePowerLifecycle();
    if (taskSensorHandle && taskSensorHandle->parked && !fw::sensor::parked())
    {
        taskSensorHandle->parked = false;
        if (fw::sensor::waitAtBoundary())
        {
            record(Event::SensorResume);
            record(Event::Init, false);
            if (!railsReady()) record(Event::UnpoweredSensor);
        }
    }
}
void delay(unsigned long ms)
{
    assert(!restoreGuardHeld && !activityLocked && !pmuHeld);
    now += ms;
    if (onDelay)
    {
        const auto hook = onDelay;
        onDelay = nullptr;
        hook();
    }
}
void setCpuFrequencyMhz(unsigned frequency)
{
    if (frequency != 80)
        assert(restoreGuardHeld && !radioHalBusy && !fifoBusy && !rf2Active);
    cpu = frequency;
    record(Event::Cpu, frequency);
}
unsigned powerControlValue(const PowerControl &control)
{
    return (static_cast<uint8_t>(control.gpio) << 1) | unsigned(control.active);
}
bool RestoreBoardRails(uint8_t &nextRail)
{
    assert(!readHeld && !pauseHeld && !restoreGuardHeld && gateHeld && !pmuHeld);
#ifdef NAWS4
    if (!powerControlReady)
        return false;
    if (pmuOnline)
    {
        const fw::bus::I2cVendorLease lease(fw::board::pmuDevice(), 0);
        if (!lease)
            return false;
    }
#endif
    if (simulateBoardRails)
    {
        while (nextRail < 5)
        {
            record(Event::BoardRailAttempt, nextRail);
            if (nextRail == failedBoardRail)
                return false;
            ++nextRail;
            if (contendAfterBoardRails && nextRail == 5)
                radioHalBusy = true;
        }
    }
    return true;
}

static bool displayDark = false; // Since the last time that the power was there.
void PowerOnGPIO(const PowerControl &control)
{
    assert(!readHeld && restoreGuardHeld && gateHeld && !pmuHeld && !radioHalBusy && !fifoBusy && !rf2Active);
    pwr_status = true;
    displayDark = false;
    controlOff &= control.gpio != 40;
    record(Event::ControlOn, powerControlValue(control));
    record(Event::PowerOn);
}
void darkenDisplay(bool forGood)
{
    assert(gateHeld && !readHeld && !pmuHeld && !restoreGuardHeld);
    displayDark = true;
    record(forGood ? Event::DisplayDarkForGood : Event::DisplayDark);
}
static void powerOff(const PowerControl &control)
{
    assert(!readHeld);
    if (config.pwr_mode == MODE_A && !shutdownPause)
    {
        assert(taskSensorHandle && fw::sensor::parked());
        if (onSensorPark)
            onSensorPark();
    }
    if (config.pwr_mode == MODE_B && !shutdownPause)
        assert(!taskSensorHandle);
    pwr_status = false;
    controlOff |= control.gpio == 40;
    record(Event::ControlOff, powerControlValue(control));
    record(Event::PowerOff);
}
bool fw::board::tryPowerOff(const PowerControl &control, const fw::radio::RestClaim &rest)
{
    assert(rest.mayCut());
    assert(gateHeld && !pmuHeld && !restoreGuardHeld);
    check(displayDark, "Cut the power before the panel was off");
#ifdef NAWS4
    if (!::powerControlReady)
        return false;
    if (::pmuOnline)
    {
        const fw::bus::I2cVendorLease lease(pmuDevice(), 0);
        if (!lease)
            return false;
    }
#endif
    if (!boardOffAllowed)
        return false;
    powerOff(control);
    return true;
}
bool txIdle()
{
    assert(!activityLocked && !readHeld && !pmuHeld && !restoreGuardHeld);
    if (onTxIdle)
    {
        const auto hook = onTxIdle;
        onTxIdle = nullptr;
        hook();
    }
    return !pendingInet;
}

RadioRestoreGuard::RadioRestoreGuard()
{
    assert(!readHeld && !pauseHeld && !restoreGuardHeld);
    record(Event::RestoreGuardTry);
    if (radioHalBusy || fifoBusy || rf2Active)
        return;
    locked_ = restoreGuardHeld = true;
    record(Event::RestoreGuardAcquire);
}

RadioRestoreGuard::~RadioRestoreGuard()
{
    if (locked_)
    {
        assert(restoreGuardHeld);
        restoreGuardHeld = false;
        record(Event::RestoreGuardRelease);
    }
}

bool FakePMU::enableRail(unsigned bit)
{
    assert(!restoreGuardHeld && gateHeld && pmuHeld);
    record(Event::RailAttempt, bit);
    if (static_cast<int>(bit) == failedRail)
        return false;
    setRail(bit, true);
    if (contendAfterRail && bit == 0)
        radioHalBusy = true;
    return true;
}

bool FakePMU::disableRail(unsigned bit)
{
    assert(gateHeld && pmuHeld);
    if (static_cast<int>(bit) == failedDisable)
    {
        if (failedDisableAfterWrite)
            setRail(bit, false);
        return false;
    }
    setRail(bit, false);
    return true;
}
int FakePMU::readRegister(uint8_t reg) const
{
    assert(pmuHeld && reg == XPOWERS_AXP2101_STATUS2);
    if (statusReadFailed)
        return -1;
    return isCharging() ? 0x20 : 0x40;
}
void FakePMU::setRail(unsigned bit, bool enabled)
{
    if (enabled) rails |= 1u << bit;
    else rails &= ~(1u << bit);
    record(Event::Rail, rails);
}

void FakeWiFi::disconnect(bool) {}
void FakeWiFi::persistent(bool) {}
void FakeWiFi::mode(int mode) { assert(mode == WIFI_OFF); record(Event::WiFiOff); }
bool APRS_radioResting() { return radioRests; }
bool APRS_radioInUse() { return radioInUse; }
statusType status{};
static uint32_t heard = 0;
uint32_t radioFrames() { return heard; }
static bool radioReceives = true, radioPinStuck = false;
uint64_t APRS_wakePins()
{
    check(radioRests, "The radio works while its pins are read");
    return radioInUse && radioReceives && restLevel == RadioRest::Hold ? 1ull << radioPin : 0;
}
#if FW_HAS_AXP2101
void FakePMU::clearIrqStatus()
{
    assert(pmuHeld);
    pmuEvent = false;
}
#endif
static bool supplyStaysOff = false;
RestAnswer APRS_rest(RadioRest level, bool *began)
{
    assert(!activityLocked && !readHeld && !pmuHeld && !restoreGuardHeld && level != RadioRest::None);
    if (radioAnswer != RestAnswer::Resting)
        return radioAnswer;
    if (std::exchange(radioRests, true))
        return RestAnswer::Resting;
    if (began)
        *began = true;
    restLevel = level;
    record(Event::RadioRests, pwr_status);
    if (onRadioRest)
        std::exchange(onRadioRest, nullptr)();
    return RestAnswer::Resting;
}
void APRS_resume()
{
    assert(!readHeld && !pmuHeld && !restoreGuardHeld);
    if (!radioRests)
        return;
    const bool parked = powerSnapshotForTest().state == fw::power::State::ParkedA;
    const bool held = restLevel == RadioRest::Hold && standbyCutsRadio;
    check(supplyStaysOff || ((pwr_status || parked || held) && radioSupplied()), "The radio goes on without its supply");
    check(radioSetup.interrupt && radioSetup.type == GPIO_INTR_POSEDGE && !radioSetup.wakes,
          "The radio goes on without its interrupt");
    if (radioInUse && radioReceives && radioPinHigh && !radioPinStuck)
    {
        ++heard; // The next pass of the poll reads the frame.
        radioPinHigh = false;
    }
    radioRests = false;
    record(Event::RadioGoesOn);
}
fw::settings::Read::Read() : held(readAllowed && !readHeld)
{
    assert(!activityLocked);
    if (held) readHeld = true;
}
fw::settings::Read::~Read()
{
    if (held) readHeld = false;
}
fw::settings::Pause::Pause() : held(pauseAllowed && !pauseHeld)
{
    if (held) pauseHeld = true;
    record(held ? Event::Pause : Event::PauseDenied);
    if (held && onPause)
        onPause();
}
fw::settings::Pause::~Pause()
{
    if (held)
    {
        pauseHeld = false;
        record(Event::Unpause);
    }
}

void esp_sleep_pd_config(int, int) {}
// A source stays armed until it is disabled, also over a light sleep.
enum WakeSource : unsigned { ByButton = 2, ByTimer = 4, ByGpio = 8 };
unsigned armed = 0;
int esp_sleep_disable_wakeup_source(int source)
{
    assert(source == ESP_SLEEP_WAKEUP_ALL);
    armed = 0;
    return ESP_OK;
}
int rtc_gpio_deinit(gpio_num_t pin)
{
    check(count(Event::LightSleep) > 0, "A pin was given back before the sleep");
    record(Event::PinBack, pin);
    return ESP_OK;
}
void esp_sleep_enable_ext1_wakeup(int, int) { armed |= ByButton; record(Event::GpioWake); }
void esp_deep_sleep_enable_gpio_wakeup(int, int) { armed |= ByGpio; record(Event::GpioWake); }
void gpio_wakeup_enable(gpio_num_t pin, int level)
{
    if (pin == radioPin)
    {
        check(level == GPIO_INTR_HIGH_LEVEL && !radioSetup.interrupt, "The interrupt of the radio would never end");
        radioSetup.type = level;
        radioSetup.wakes = true;
        record(Event::RadioWake, pin);
        return;
    }
    check(level == GPIO_INTR_LOW_LEVEL && (pin == pmuPin || pin == buttonPin), "A wrong pin wakes");
    if (pin == pmuPin)
    {
        check(digitalRead(pin) == HIGH, "An old event of the PMU ends the sleep at once");
        pmuWakes = true;
    }
    record(Event::GpioWake);
}
void gpio_wakeup_disable(gpio_num_t pin) { (pin == radioPin ? radioSetup.wakes : pmuWakes) = false; }
void gpio_set_intr_type(gpio_num_t pin, int type) { assert(pin == radioPin); radioSetup.type = type; }
void gpio_intr_disable(gpio_num_t pin) { assert(pin == radioPin); radioSetup.interrupt = false; }
void gpio_intr_enable(gpio_num_t pin)
{
    assert(pin == radioPin);
    check(radioSetup.type == GPIO_INTR_POSEDGE, "The interrupt of the radio never ends");
    radioSetup.interrupt = true;
}
void esp_sleep_enable_timer_wakeup(uint64_t value) { armed |= ByTimer; wakeUs = value; record(Event::TimerWake); }
void esp_sleep_enable_gpio_wakeup() { armed |= ByGpio; }
int esp_light_sleep_start()
{
    CHECK_POWER(SleepingB, EnterB, None, Changed, 0);
    check(pauseHeld && gateHeld && !pmuHeld, "Admission not held in light sleep");
    check(!pwr_status, "Light sleep entered without power off");
    check(live(true) == 0 && live(false) == 0, "Workers still alive during light sleep");
    check(radioRests, "The CPU stops while a radio works");
    check(!radioInUse || (restLevel == RadioRest::Hold && radioSupplied()), "A radio in use was stopped in Mode B");
    check(radioInUse || radioSupplied() == (restLevel == RadioRest::Hold), "Wrong supply of a radio without a use");
    check((armed & ByTimer) && (radioInUse || !radioSetup.wakes), "Wrong wake sources in Mode B");
    record(Event::LightSleep);
    if (radioSetup.wakes && (radioPinHigh || frameInSleep))
    {
        radioPinHigh = true;
        now += 5;
    }
    else if (!lightResult) now += wakeUs / 1000;
    if (onLightReturn) onLightReturn();
    wakeNeedsAdcRefresh = true;
    return lightResult;
}

void fw::board::invalidateAdcAfterSleep()
{
    check(wakeNeedsAdcRefresh && pauseHeld && gateHeld && !pmuHeld,
          "ADC invalidation must precede restoration and worker restart");
    check(!live(true) && !live(false), "ADC invalidated after worker restart");
    wakeNeedsAdcRefresh = false;
}
struct DeepSleep {};
int lossesKept = 0;
void keepLostInSleep()
{
    check(!count(Event::DeepSleep), "The lost packets are counted after the sleep");
    ++lossesKept;
}
int countsKept = 0;
void keepTelemetryCounts() { ++countsKept; }
void esp_deep_sleep_start()
{
    check(pauseHeld && gateHeld && !pmuHeld, "Admission not held in deep sleep");
    record(Event::DeepSleep);
    throw DeepSleep{};
}

void begin(int mode)
{
    config.pwr_mode = mode;
    fw::power::initActivity(now, config.pwr_stanby_delay);
    fw::power::setStandbyDeadline(0);
    startBootTasks();
    trace.clear();
}

void advance(uint32_t duration = 3000)
{
    now += duration;
    servicePower();
}

bool awake()
{
    return railsReady() && !fw::power::isPowerSaving() && live(true) == 1 && live(false) == 1 &&
           taskSensorHandle && taskNetworkHandle && !taskSensorHandle->parked;
}

void checkWake(int oldMode)
{
    check(awake(), "Did not restore power and exactly one running worker of each kind");
    if (oldMode == MODE_A)
        CHECK_POWER(Awake, RestoreResult, None, Changed, 0);
    else
        CHECK_POWER(Awake, WorkerStartResult, None, Changed, 0);
#if defined(__XTENSA__)
    check(cpu == (oldMode == MODE_B ? 240u : 160u), "Wrong wake CPU frequency");
#else
    (void)oldMode;
    check(cpu == 160, "Wrong wake CPU frequency");
#endif
    check(!pauseHeld, "Save pause leaked across wake");
    check(count(Event::PowerOn) == 1, "Expected a single power restore");
    check(!count(Event::DeepSleep), "Deep sleep dispatched before restore");
}

void normal(int mode)
{
    begin(mode);
    TaskHandle_t network = taskNetworkHandle, sensor = taskSensorHandle;
    for (int i = 0; i < 1000; ++i)
    {
        trace.clear();
        servicePower();
        if (mode == MODE_A)
        {
            CHECK_POWER(ParkedA, EnterA, None, Changed, 0);
            check(fw::power::isPowerSaving() && !pwr_status && cpu == 80, "Expected controlled standby A");
            check(taskNetworkHandle == network && taskSensorHandle == sensor, "A replaced worker");
            check(sensor->parked && !network->parked, "A did not park only the sensor");
            check(!count(Event::SensorInvalidate), "A invalidated cached visibility while parked");
        }
        if (!awake()) advance();
        checkWake(mode);
        check(count(Event::PowerOff) == 1, "Expected one power-off per cycle");
        if (mode == MODE_A)
        {
            check(taskSensorHandle == sensor && taskNetworkHandle == network, "A did not reuse tasks");
            check(!count(Event::NetworkCreate) && !count(Event::SensorCreate), "A recreated tasks");
            ordered({Event::SensorPark, Event::PowerOff, Event::PowerOn,
                     Event::SensorInvalidate, Event::SensorResume, Event::Init});
        }
        else
        {
            check(count(Event::LightSleep) == 1 && count(Event::WiFiOff) == 1, "B skipped light sleep");
            check(count(Event::NetworkDelete) == 1 && count(Event::SensorDelete) == 1 &&
                  count(Event::NetworkCreate) == 1 && count(Event::SensorCreate) == 1, "B worker counts differ");
            ordered({Event::SensorPark, Event::Pause, Event::NetworkDelete, Event::SensorDelete,
                     Event::PowerOff, Event::WiFiOff, Event::TimerWake,
                     Event::LightSleep, Event::Unpause, Event::PowerOn, Event::SensorInvalidate,
                     Event::NetworkCreate, Event::SensorCreate, Event::Init});
        }
        check(wakeUs == 0 || wakeUs == 2000000, "Sleep timer duration changed");
        now += 3000;
    }
}

void sensorAdmission(int mode, const std::string &cause)
{
    begin(mode);
    TaskHandle_t original = taskSensorHandle;
    if (cause == "busy")
        sensorBusyTicks = 121;
    else if (cause == "late")
        sensorBusyTicks = 120;
    else if (cause == "tx")
        onParkWait = [] { pendingInet = true; };
    else if (cause == "mode")
        onParkWait = [] { config.pwr_mode = MODE_C; };
    else if (cause == "read")
        onParkWait = [] { readAllowed = false; };
    else if (cause == "control")
        onParkWait = [] { ++config.pwr_gpio; };
    else if (cause == "activity")
        onParkWait = [] { fw::power::noteStandbyActivity(60000); };
    else if (cause == "tick")
        onParkWait = [] { timeSleep = now + 5000; };
    const uint32_t before = now;
    servicePower();
    check(awake() && !count(Event::PowerOff) && !count(Event::NetworkDelete) &&
          !count(Event::SensorDelete) && !count(Event::Init),
          "Sensor admission changed hardware or lost worker on rollback");
    check(taskSensorHandle == original && !fw::sensor::parked(),
          "Failed admission left the old worker parked");
    if (cause == "busy" || cause == "late")
    {
        check(now - before == 120 && !count(Event::Pause),
              "Sensor admission timeout exceeded bound or held Pause");
        if (mode == MODE_A)
            CHECK_POWER(Awake, EnterA, SensorBusy, Deferred, 0);
        else
            CHECK_POWER(Awake, EnterB, SensorBusy, Deferred, 0);
    }
    if (cause == "tick")
        check(timeSleep == now + 5000, "Admission cleared tracker TX postponement");
    sensorBusyTicks = 0;
    pendingInet = false;
    readAllowed = true;
    config.pwr_mode = mode;
    fw::power::setStandbyDeadline(0);
    advance(cause == "tick" ? 6000 : 3000);
    if (mode == MODE_A)
        check(fw::sensor::parked() && !pwr_status, "A failed to retry park after rollback");
    else
        checkWake(MODE_B);
}

void tickClaimRace(int mode)
{
    begin(mode);
    onMillis = [] { timeSleep.store(now + 5000); };
    servicePower();
    check(awake() && timeSleep.load() == now + 5000 && !count(Event::PowerOff) &&
          !count(Event::SensorPark) && !count(Event::Pause),
          "Sleep check CAS overwrote a concurrent tracker postponement");
}

void updateDuringStandby(int mode)
{
    begin(mode);
    check(fw::beginUpdate() == fw::UpdateStart::Ok, "Cannot start update");
    advance(31000);
    check(!count(Event::DeepSleep) && !count(Event::LightSleep) && fw::updateRuns(),
          "Sleep interrupted an update");
    fw::endUpdate();
    onPause = [] {
        check(fw::beginUpdate() == fw::UpdateStart::Busy, "Update started during sleep");
    };
    try { advance(); } catch (const DeepSleep &) {}
    check(count(mode == MODE_C ? Event::DeepSleep : Event::LightSleep) == 1,
          "Sleep did not resume after a failed update");
    check(fw::beginUpdate() == fw::UpdateStart::Ok, "Sleep did not release admission");
    fw::endUpdate();
}

void normalC()
{
    begin(MODE_C);
    try { servicePower(); }
    catch (const DeepSleep &) {}
    CHECK_POWER(Awake, EnterC, None, Unchanged, 0);
    check(count(Event::DeepSleep) == 1 && !pwr_status && wakeUs == 2000000, "Expected deep sleep C");
    check(lossesKept == 1, "The lost packets were not counted");
    check(countsKept == 1, "The telemetry counts were not kept for after the sleep");
    ordered({Event::Pause, Event::RadioRests, Event::PowerOff, Event::GpioWake,
             Event::TimerWake, Event::DeepSleep});
}

// Nothing is parked, stopped or switched off for a sleep that is refused.
void checkUntouched(TaskHandle_t sensor)
{
    check(awake() && taskSensorHandle == sensor, "A refused sleep lost a worker");
    check(!count(Event::SensorPark) && !count(Event::Pause) && !count(Event::NetworkDelete) &&
          !count(Event::SensorDelete) && !count(Event::PowerOff) && !count(Event::DisplayDark) &&
          !count(Event::WiFiOff) && !count(Event::LightSleep), "A refused sleep touched the device");
}

// A computer on the USB port of the chip would lose that port in a light sleep.
void usbHostB()
{
    begin(MODE_B);
    TaskHandle_t sensor = taskSensorHandle;
    usbPlugged = true;
    servicePower();
    if (chipUsbPort)
    {
        for (int pass = 0; pass < 3; ++pass)
        {
            CHECK_POWER(Awake, EnterB, UsbHost, Deferred, 0);
            checkUntouched(sensor);
            advance(1001);
        }
        usbPlugged = false; // The next check sleeps.
        advance(1001);
    }
    check(count(Event::LightSleep) == 1, "No light sleep without a computer on the USB port");

    // Connected while the chip slept: the check after the standby delay sees it.
    usbPlugged = true;
    if (!awake()) advance();
    trace.clear();
    advance(config.pwr_stanby_delay * 1000UL + 1001);
    if (!chipUsbPort)
    {
        check(count(Event::LightSleep) == 1, "A chip without a USB port refused a sleep");
        return;
    }
    CHECK_POWER(Awake, EnterB, UsbHost, Deferred, 0);
    sensor = taskSensorHandle;
    checkUntouched(sensor);
}

// Plugged in between the first question and the last one before the sleep.
void usbHostLateB()
{
    begin(MODE_B);
    const TaskHandle_t sensor = taskSensorHandle;
    onParkWait = [] { usbPlugged = true; };
    servicePower();
    if (!chipUsbPort)
    {
        check(count(Event::LightSleep) == 1, "A chip without a USB port refused a sleep");
        return;
    }
    CHECK_POWER(Awake, EnterB, UsbHost, Deferred, 0);
    check(awake() && taskSensorHandle == sensor && !fw::sensor::parked(),
          "A refused sleep left the worker parked");
    check(!count(Event::PowerOff) && !count(Event::NetworkDelete) && !count(Event::SensorDelete) &&
          !count(Event::DisplayDark) && !count(Event::LightSleep), "A refused sleep touched the device");
}

// Mode A and Mode C stop no CPU that a computer talks to: A keeps it running, C resets.
void usbHostOtherModes(int mode)
{
    begin(mode);
    usbPlugged = true;
    try { servicePower(); }
    catch (const DeepSleep &) {}
    if (mode == MODE_A)
        CHECK_POWER(ParkedA, EnterA, None, Changed, 0);
    else
        check(count(Event::DeepSleep) == 1, "Expected deep sleep C");
}

// Inject at the instant light sleep returns, before coordinator dispatches again.
int requestedMode;
void switchMode() { config.pwr_mode = requestedMode; }
void disable() { config.pwr_en = false; }
void queueInet() { pendingInet = true; }
void postponeTick() { timeSleep = now + 60000; }

void switchCase(int from, int to)
{
    begin(from);
    requestedMode = to;
    if (from == MODE_B) onLightReturn = to < 0 ? disable : switchMode;
    servicePower();
    if (from == MODE_A)
    {
        check(!pwr_status, "A did not enter standby");
        if (to < 0) disable(); else switchMode();
    }
    if (!awake()) advance();
    checkWake(from);
    if (from == MODE_A)
        check(!count(Event::NetworkCreate) && !count(Event::SensorCreate), "Mode A wake recreated tasks");
    else
        check(count(Event::NetworkCreate) == 1 && count(Event::SensorCreate) == 1, "Mode B wake omitted task creation");
}

void blockedWake(const std::string &reason)
{
    const int mode = reason == "charging" ? MODE_A : MODE_B;
    begin(mode);
    if (reason == "inet") onLightReturn = queueInet;
    if (reason == "time_sleep") onLightReturn = postponeTick;
    servicePower();
    if (reason == "charging")
    {
        check(!pwr_status, "A did not enter standby");
        PMU.charging = true;
        config.pwr_mode = MODE_B;
    }
    if (!awake()) advance();
    checkWake(mode);
}

void networkBlocked(const std::string &reason)
{
    begin(MODE_B);
    TaskHandle_t network = taskNetworkHandle;
    if (reason != "pause")
    {
        char raw[300]{};
        aprsClient.poll(raw);
        input = "# aprsc 2.1\r\n";
        aprsClient.poll(raw);
        input = "# logresp HS5TQA-10 verified, server T2TEST\r\n";
        aprsClient.poll(raw);
        check(aprsClient.receiving(), "Fixture could not verify APRS test session");
    }
    if (reason == "socket") busy = true;
    if (reason == "network") networkIdle = false;
    if (reason == "pause") pauseAllowed = false;
    servicePower();
    if (reason == "pause")
        CHECK_POWER(Awake, EnterB, PauseBusy, Retry, 1);
    else if (reason == "network")
        CHECK_POWER(Awake, EnterB, NetworkBusy, Retry, 1);
    else
        CHECK_POWER(Awake, EnterB, SocketBusy, Retry, 1);
    check(awake() && taskNetworkHandle == network && !pauseHeld, "Failed admission left resources unavailable");
    check(!count(Event::PowerOff) && !count(Event::NetworkDelete) && !count(Event::WiFiOff),
          "Failed admission caused a destructive operation");
    check(networkIdle == (reason != "network"), "Network idle claim was not restored correctly");
    if (reason == "socket") check(!aprsClient.receiving(), "Busy stop did not revoke APRS session rights");
    if (reason == "network") check(aprsClient.receiving(), "Busy network lost APRS session rights");
    busy = false;
    networkIdle = true;
    pauseAllowed = true;
    advance(1001);
    if (!awake()) advance();
    checkWake(MODE_B);
    check(count(Event::LightSleep) == 1, "Admission failed to retry after release");
}

void restartFailure(const std::string &reason)
{
    begin(MODE_B);
    failSensor = reason != "network";
    failNetwork = reason != "sensor";
    servicePower();
    CHECK_POWER(Starting, WorkerStartResult, CreateFailed, Retry, 1);
#ifdef POWER_FSM_TEST
    const auto starting = powerSnapshotForTest();
#endif
    check(count(Event::PowerOn) == 1 && pwr_status, "Did not restore power before retry");
    check((!failNetwork || !taskNetworkHandle) && (!failSensor || !taskSensorHandle), "Failed worker got a handle");
    config.pwr_en = false;
    timeSleep = now + 60000;
    const int failures = count(Event::NetworkFail) + count(Event::SensorFail);
    advance(999);
    CHECK_POWER(Starting, WorkerStartResult, CreateFailed, Retry, 1);
#ifdef POWER_FSM_TEST
    check(starting.sinceMs == powerSnapshotForTest().sinceMs, "Waiting reset Starting timestamp");
#endif
    check(count(Event::NetworkFail) + count(Event::SensorFail) == failures, "Retry ran before cadence");
    advance(1);
    CHECK_POWER(Starting, WorkerStartResult, CreateFailed, Retry, 2);
    check(count(Event::NetworkFail) + count(Event::SensorFail) == 2 * failures, "Missing worker not retried");
    failNetwork = false;
    advance(1000);
    check(taskNetworkHandle && live(false) == 1, "Network retry did not succeed");
    if (failSensor)
        check(!taskSensorHandle && !live(true), "Sensor failure acquired a handle");
    failSensor = false;
    advance(1000);
    checkWake(MODE_B);
    check(count(Event::SensorInvalidate) == 1, "B retry did not preserve one visibility invalidation");
    ordered({Event::PowerOn, Event::SensorInvalidate});
    check(count(Event::PowerOff) == 1 && count(Event::NetworkCreate) == 1 &&
          count(Event::SensorCreate) == 1, "Restart retry duplicated resources");
}

void railOrder(int mode)
{
    begin(mode);
    servicePower();
    if (!awake()) advance();
    checkWake(mode);
    check(!count(Event::UnpoweredSensor), "Sensor init/start/resume before power rails restored");
    uint32_t enabledAt = 0;
    for (const auto &entry : trace)
    {
        if (entry.event == Event::Rail && entry.value == 0xff)
            enabledAt = entry.at;
        else if (entry.event == Event::Init)
            check(enabledAt && entry.at - enabledAt >= 100, "Sensor initialized before rail settling");
    }
}

void railFailure(int mode)
{
    begin(mode);
    PMU.failedRail = anyRail;
    servicePower();
    if (mode == MODE_A) advance();
    if (mode == MODE_A)
        CHECK_POWER(RestoreA, RestoreResult, PmuRailFailed, Retry, 1);
    else
        CHECK_POWER(RestoreB, RestoreResult, PmuRailFailed, Retry, 1);
    check(fw::power::isPowerSaving() && !railsReady(), "Rail error published awake state");
    check(!count(Event::Init) && !count(Event::SensorCreate) && !count(Event::SensorResume),
          "Rail error released sensor");
    check(count(Event::PowerOn) == 1, "PowerOn missing before PMU restore");
    const int attempts = count(Event::RailAttempt);
    config.pwr_en = false;
    advance(999);
    check(count(Event::RailAttempt) == attempts, "Rail retries busy-looped");
    PMU.failedRail = -1;
    advance(1);
    checkWake(mode);
    check(count(Event::Cpu) == 2, "Retried CPU change");
    check(count(Event::RailAttempt) == railCount + 1, "Retried an already enabled PMU rail");
}

void changePins()
{
    config.pwr_gpio = 17;
    config.pwr_active = !config.pwr_active;
}

void pinsCase(int mode, bool undefined)
{
    config.pwr_gpio = undefined ? -1 : 40;
    config.pwr_active = false;
    const auto used = powerControlValue({config.pwr_gpio, config.pwr_active});
    begin(mode);
    if (mode == MODE_B) onLightReturn = changePins;
    servicePower();
    if (mode == MODE_A)
    {
        check(!pwr_status, "A did not power down");
        changePins();
        timeSleep = now + 60000;
        pendingInet = true;
        servicePower();
    }
    checkWake(mode);
    for (const auto &entry : trace)
    {
        if (entry.event == Event::ControlOn || entry.event == Event::ControlOff)
            check(entry.value == used, "Used changed GPIO or polarity to restore");
    }
}

void manualA()
{
    begin(MODE_A);
    auto network = taskNetworkHandle;
    curTab = 6;
    pressButton(201);
    check(network->parked && !manualWiFi && networkIdle, "Manual Wi-Fi OFF did not suspend task");
    trace.clear();
    servicePower();
    config.pwr_en = false;
    servicePower();
    checkWake(MODE_A);
    check(network == taskNetworkHandle && network->parked, "A resumed or replaced a manually suspended network");
    check(!manualWiFi && networkIdle, "A changed manual Wi-Fi ownership");
}

void manualB()
{
    begin(MODE_B);
    const auto network = taskNetworkHandle;
    const auto sensor = taskSensorHandle;
    curTab = 6;
    pressButton(201);
    check(network->parked && !manualWiFi && networkIdle, "Manual Wi-Fi OFF did not suspend task");
    trace.clear();

    servicePower();
    advance(1001);
    CHECK_POWER(Awake, EnterB, ManualSuspend, Deferred, 0);
    check(awake() && network == taskNetworkHandle && sensor == taskSensorHandle &&
          network->parked && !manualWiFi && networkIdle && !pauseHeld,
          "Mode B replaced or resumed a manually suspended network");
    check(!count(Event::NetworkDelete) && !count(Event::SensorDelete) &&
          !count(Event::PowerOff) && !count(Event::WiFiOff) && !count(Event::LightSleep),
          "Mode B destroyed resources while manual Wi-Fi was off");

    check(wifiApplyRequests == 0, "Manual Wi-Fi OFF asked for the radio");
    pressButton(201);
    check(wifiApplyRequests == 1, "Manual Wi-Fi ON did not ask the network task for the radio");
    check(network == taskNetworkHandle && !network->parked && manualWiFi && networkIdle,
          "Manual Wi-Fi ON did not resume the original worker");
    trace.clear();
    advance(1001);
    checkWake(MODE_B);
    check(count(Event::LightSleep) == 1 && count(Event::NetworkDelete) == 1 &&
          count(Event::NetworkCreate) == 1, "Mode B did not retry after manual Wi-Fi ON");
}

void wifiDisabledAtBoot()
{
    begin(MODE_B);
    // The network worker still runs when its configured Wi-Fi mode is off.
    manualWiFi = false;
    check(!taskNetworkHandle->parked && networkIdle, "Fixture network is not runnable");
    servicePower();
    checkWake(MODE_B);
    check(count(Event::LightSleep) == 1 && count(Event::NetworkDelete) == 1 &&
          count(Event::NetworkCreate) == 1, "Wi-Fi disabled at boot blocked Mode B");
}

void radioBootRetry(bool poll)
{
    config.pwr_en = false;
    failAprs = !poll;
    failPoll = poll;
    begin(MODE_A);
    check(!taskAPRSPollHandle && !radioPollStarted, "Failed poll accepted work");
    check(taskAPRSHandle == (poll ? &aprsWorker : nullptr), "Wrong APRS handle after failure");
    check(live(true) == int(poll) && live(false) == int(poll), "Started producers without APRS");
    const auto firstNetwork = taskNetworkHandle;
    const auto firstSensor = taskSensorHandle;
    servicePower();
    CHECK_POWER(Starting, WorkersMissing, None, Changed, 0);
    advance(999);
    check(aprsAttempts == 1 && pollAttempts == unsigned(poll), "Early retry");
    advance(1);
    CHECK_POWER(Starting, WorkerStartResult, CreateFailed, Retry, 1);
    failAprs = failPoll = false;
    advance(1000);
    CHECK_POWER(Awake, WorkerStartResult, None, Changed, 0);
    check(awake() && taskAPRSHandle == &aprsWorker && taskAPRSPollHandle == &pollWorker,
          "Boot worker did not recover");
    if (poll)
        check(firstNetwork == taskNetworkHandle && firstSensor == taskSensorHandle, "Recreated a live worker");
    receiveRadio();
    check(radioPollStarted, "Poll did not announce readiness");
    startBootTasks();
    advance(1000);
    check(aprsAttempts == (poll ? 1u : 3u) && pollAttempts == (poll ? 3u : 1u), "Duplicate radio task");
}

void optionalBootRetry(bool serial)
{
    config.ext_tnc_enable = config.gnss_enable = true;
    failSerial = serial;
    failGps = !serial;
    begin(MODE_B);
    check(taskSerialHandle == (serial ? nullptr : &serialWorker) &&
          gpsHandle == (serial ? &gpsWorker : nullptr), "Failed worker published a handle");
    servicePower();
    CHECK_POWER(Starting, WorkersMissing, None, Changed, 0);
    advance(999);
    check(serialAttempts == 1 && gpsAttempts == 1, "Optional retry before deadline");
    advance(1);
    CHECK_POWER(Starting, WorkerStartResult, CreateFailed, Retry, 1);
    check(serialAttempts == (serial ? 2u : 1u) && gpsAttempts == (serial ? 1u : 2u),
          "Retried a healthy worker");
    failSerial = failGps = false;
    readAllowed = false;
    advance(1000);
    check(bootTasksPending() && !count(Event::LightSleep), "Busy settings lost the retry");
    readAllowed = true;
    advance(1000);
    CHECK_POWER(Awake, WorkerStartResult, None, Changed, 0);
    check(awake() && !bootTasksPending() && taskSerialHandle == &serialWorker && gpsHandle == &gpsWorker,
          "Optional worker did not recover");
    startBootTasks();
    advance(3000);
    checkWake(MODE_B);
    check(count(Event::LightSleep) == 1 && taskSerialHandle == &serialWorker && gpsHandle == &gpsWorker,
          "Mode B replaced an optional worker");
    check(serialAttempts == (serial ? 3u : 1u) && gpsAttempts == (serial ? 1u : 3u) &&
          aprsAttempts == 1 && pollAttempts == 1, "Boot retry created a duplicate");
}

void cancelOptionalRetry()
{
    config.ext_tnc_enable = config.gnss_enable = true;
    failSerial = failGps = true;
    begin(MODE_B);
    servicePower();
    config.ext_tnc_enable = config.gnss_enable = false;
    failSerial = failGps = false;
    advance(1000);
    CHECK_POWER(Awake, WorkerStartResult, None, Changed, 0);
    startBootTasks();
    advance(3000);
    checkWake(MODE_B);
    check(!bootTasksPending() && !taskSerialHandle && !gpsHandle && serialAttempts == 1 && gpsAttempts == 1,
          "A disabled worker was retried");
}

void bootRetry(bool manual)
{
    config.pwr_en = false;
    failNetwork = !manual;
    failSensor = manual;
    begin(MODE_A);
    if (manual) vTaskSuspend(taskNetworkHandle);
    const auto existing = manual ? taskNetworkHandle : taskSensorHandle;
    pendingInet = true;
    timeSleep = now + 60000;
    servicePower();
    CHECK_POWER(Starting, WorkersMissing, None, Changed, 0);
    failNetwork = failSensor = false;
    advance(999);
    check(!count(Event::NetworkCreate) && !count(Event::SensorCreate), "Boot retry ran before cadence");
    advance(1);
    check(awake(), "Boot create failure was not recovered");
    check(existing == (manual ? taskNetworkHandle : taskSensorHandle), "Recreated healthy worker on boot retry");
    if (manual)
        check(existing->parked, "Boot retry resumed a manually suspended network");
    check(!count(Event::PowerOn) && !count(Event::PowerOff) && !count(Event::NetworkDelete),
          "Boot retry changed power or deleted worker");
}

void forcedPending()
{
    begin(MODE_A);
    servicePower();
    receiveRadio();
    pendingInet = true;
    timeSleep = now + 60000;
    config.pwr_mode = MODE_C;
    PMU.charging = true;
    servicePower();
    checkWake(MODE_A);
    check(!fw::power::activityPending(), "Stale wake request remained after forced restore");
}

void wakePending()
{
    begin(MODE_A);
    servicePower();
    pressButton(1);
    check(fw::power::activityPending() && pageWanted && !curTab, "Short button did not request wake");
    pendingInet = true;
    advance(1001);
    CHECK_POWER(ParkedA, WakeCheckA, TxBusy, Deferred, 0);
    check(fw::power::activityPending() && fw::power::isPowerSaving() && !pwr_status, "Normal wake request was lost when TX was pending");
    pendingInet = false;
    advance(1001);
    checkWake(MODE_A);
}

void busyRead()
{
    begin(MODE_A);
    readAllowed = false;
    servicePower();
    CHECK_POWER(Awake, SleepCheck, SettingsBusy, Deferred, 0);
    check(awake() && !count(Event::PowerOff), "Admitted sleep without coherent settings");
    readAllowed = true;
    advance(1001);
    check(fw::power::isPowerSaving() && !pwr_status, "Did not defer and retry admission");
    readAllowed = false;
    config.pwr_gpio = 12;
    config.pwr_active = false;
    PMU.charging = true;
    advance(3000);
    checkWake(MODE_A);
    for (const auto &entry : trace)
        if (entry.event == Event::ControlOn)
            check(entry.value == powerControlValue({40, true}), "Restore lost entered GPIO while read was busy");
}

void retryAdmission()
{
    begin(MODE_B);
    pauseAllowed = false;
    servicePower();
    check(awake(), "Pause failure changed power");
    config.pwr_mode = MODE_A;
    fw::power::setStandbyDeadline(now + 60000);
    pauseAllowed = true;
    advance(1001);
    check(awake() && !count(Event::PowerOff), "Mode B retry caused a Mode A admission");
}

void strictTimers()
{
    begin(MODE_A);
    timeSleep = now;
    fw::power::setStandbyDeadline(now + 1);
    servicePower();
    check(!count(Event::PowerOff), "Entered A at equal timeSleep");
    advance(1);
    check(!count(Event::PowerOff), "Entered A at equal standby");
    advance(1000);
    check(!count(Event::PowerOff), "Entered A at next equal timeSleep");
    advance(1);
    check(fw::power::isPowerSaving() && !pwr_status, "Did not enter A after both deadlines");
    now = fw::power::standbyDeadline();
    servicePower();
    check(fw::power::isPowerSaving() && !pwr_status, "Woke A at equal standby");
    advance(1000);
    check(fw::power::isPowerSaving() && !pwr_status, "Woke A at equal timeSleep");
    advance(1);
    checkWake(MODE_A);
}

void retryBActivity()
{
    begin(MODE_B);
    pauseAllowed = false;
    servicePower();
    CHECK_POWER(Awake, EnterB, PauseBusy, Retry, 1);
    check(awake() && count(Event::PauseDenied) == 1, "Expected failed B admission");
    pauseAllowed = true;
    fw::power::setStandbyDeadline(now + 60000);
    PMU.charging = true;
    timeSleep = now + 5000;
    pendingInet = true;
    advance(5000);
    CHECK_POWER(Awake, EnterB, PauseBusy, Retry, 1);
    check(awake() && !count(Event::Pause), "B retried at equal postponed timeSleep");
    advance(1);
    CHECK_POWER(Awake, EnterB, PauseBusy, Retry, 1);
    check(awake() && !count(Event::Pause), "New activity did not defer B retry");
    pendingInet = false;
    PMU.charging = false;
    const auto deadline = fw::power::standbyDeadline();
    advance(1001);
    check(awake() && !count(Event::LightSleep), "B ignored the renewed standby");
    now = std::max<unsigned long>(deadline + 1, timeSleep + 1);
    servicePower();
    checkWake(MODE_B);
    check(count(Event::LightSleep) == 1, "B did not retry when the new deadline was due");
}

void revalidateB(const std::string &reason)
{
    begin(MODE_B);
    if (reason == "read")
        onPause = [] { readAllowed = false; };
    else if (reason == "tx")
        onPause = [] { pendingInet = true; };
    else if (reason == "mode")
        onPause = [] { config.pwr_mode = MODE_A; };
    else
        onPause = [] { config.pwr_en = false; };
    const auto network = taskNetworkHandle;
    const auto sensor = taskSensorHandle;
    servicePower();
    if (reason == "read")
        CHECK_POWER(Awake, EnterB, SettingsBusy, Retry, 1);
    else if (reason == "tx")
        CHECK_POWER(Awake, EnterB, TxBusy, Deferred, 0);
    else
        CHECK_POWER(Awake, EnterB, ConfigChanged, Rejected, 0);
    check(awake() && network == taskNetworkHandle && sensor == taskSensorHandle &&
          networkIdle && !pauseHeld, "Failed B revalidation changed task ownership");
    check(!count(Event::PowerOff) && !count(Event::LightSleep) &&
          count(Event::Pause) == 1 && count(Event::Unpause) == 1,
          "Failed B revalidation performed destructive operation or leaked pause");
    onPause = nullptr;
    readAllowed = true;
    pendingInet = false;
    config.pwr_mode = MODE_B;
    config.pwr_en = true;
    fw::power::setStandbyDeadline(now + 60000);
    advance(1001);
    check(awake() && !count(Event::PowerOff), "Cancelled B admission ignored new standby");
    now = fw::power::standbyDeadline() + 1;
    servicePower();
    checkWake(MODE_B);
}

void lightError()
{
    begin(MODE_B);
    lightResult = -1;
    onLightReturn = [] {
        config.pwr_en = false;
        pendingInet = true;
        timeSleep = now + 60000;
        readAllowed = false;
    };
    servicePower();
    checkWake(MODE_B);
}

void buoyLow()
{
    begin(MODE_A);
    servicePower();
    config.pwr_en = false;
    VBat = 3.2F;
    advance();
    CHECK_POWER(ParkedA, WakeCheckA, BatteryCut, Deferred, 0);
    check(!pwr_status && !count(Event::PowerOn), "Restored against BUOY low battery cut");
}

void buoyLowC(bool missingWorker)
{
    failNetwork = missingWorker;
    begin(MODE_C);
    failNetwork = false;
    VBat = 3.2F;
    pwr_status = false;
    fw::power::setStandbyDeadline(now + 1000);
    servicePower();
    check(!count(Event::DeepSleep), "Entered Mode C before the standby deadline");

    try { advance(1001); }
    catch (const DeepSleep &) {}
    CHECK_POWER(Awake, EnterC, None, Unchanged, 0);
    check(count(Event::DeepSleep) == 1 && !pwr_status &&
          !count(Event::PowerOn) && !count(Event::NetworkCreate) && !count(Event::SensorCreate),
          "BUOY low battery blocked Mode C or restarted a worker");
    ordered({Event::Pause, Event::RadioRests, Event::PowerOff, Event::TimerWake, Event::DeepSleep});
}

void buoyLowRetry()
{
    failNetwork = true;
    begin(MODE_B);
    VBat = 3.2F;
    pwr_status = false;
    failNetwork = false;
    servicePower();
    advance(2000);
    check(!taskNetworkHandle && !pwr_status && !count(Event::NetworkCreate) &&
          !count(Event::PowerOn) && !count(Event::LightSleep), "BUOY retried worker during low battery cut");
}

void buoyLowBReturn()
{
    begin(MODE_B);
    onLightReturn = [] {
        VBat = 3.2F;
        config.pwr_en = false;
    };
    servicePower();
    advance(1001);
    CHECK_POWER(RestoreB, RestoreResult, BatteryCut, Deferred, 0);
    check(!pwr_status && fw::power::isPowerSaving() && cpu == 80 && !taskNetworkHandle && !taskSensorHandle &&
          !count(Event::PowerOn), "Mode B restored despite the low battery cut after sleep");
    VBat = 4.0F;
    advance(1001);
    checkWake(MODE_B);
}

void buoyLowStarting()
{
    begin(MODE_B);
    failNetwork = true;
    servicePower();
    check(pwr_status && !taskNetworkHandle && taskSensorHandle, "Fixture did not partially restore B");
    failNetwork = false;
    VBat = 3.2F;
    pwr_status = false;
    config.pwr_mode = MODE_C;
    fw::power::setStandbyDeadline(now + 2000);
    trace.clear();

    advance(1001);
    check(!count(Event::NetworkCreate) && !count(Event::DeepSleep),
          "Low battery restarted a missing B worker or entered C early");
    try { advance(1001); }
    catch (const DeepSleep &) {}
    CHECK_POWER(Starting, EnterC, None, Unchanged, 1);
    check(count(Event::DeepSleep) == 1 && !count(Event::NetworkCreate) &&
          !count(Event::PowerOn), "Mode C did not enter from low battery after partial B restore");
}

enum class RestoreBlock { Hal, Fifo, Rf2 };
RestoreBlock restoreBlock;

void blockRestore()
{
    radioHalBusy = restoreBlock == RestoreBlock::Hal;
    fifoBusy = restoreBlock == RestoreBlock::Fifo;
    rf2Active = restoreBlock == RestoreBlock::Rf2;
    if (rf2Active)
        config.rf1.en = false;
    // The queue is unrelated to the radio transaction and must remain
    // pending when the coordinator succeeds at restoration.
    pendingInet = true;
    config.pwr_en = false;
    config.pwr_mode = MODE_C;
    timeSleep = now + 60000;
    PMU.charging = true;
}

void radioGuardWake(int mode, RestoreBlock block, bool error = false)
{
    begin(mode);
    restoreBlock = block;
    if (mode == MODE_B)
    {
        onLightReturn = blockRestore;
        if (error)
            lightResult = -1;
    }
    servicePower();
    if (mode == MODE_A)
    {
        blockRestore();
        servicePower();
    }

    if (mode == MODE_A)
        CHECK_POWER(RestoreA, RestoreResult, ClockBusy, Retry, 1);
    else
        CHECK_POWER(RestoreB, RestoreResult, ClockBusy, Retry, 1);
#ifdef POWER_FSM_TEST
    const auto restoring = powerSnapshotForTest();
#endif
    check(!pwr_status && fw::power::isPowerSaving() && cpu == 80 && !pauseHeld &&
          !count(Event::PowerOn) && !count(Event::Init) &&
          !count(Event::SensorResume) && !count(Event::SensorCreate),
          "Restored CPU, power or workers while a radio transaction was busy");
    check(count(Event::RestoreGuardTry) == 1 && !restoreGuardHeld, "Busy guard leaked or was not attempted");

    advance(999);
#ifdef POWER_FSM_TEST
    const auto waiting = powerSnapshotForTest();
    check(waiting.sinceMs == restoring.sinceMs && waiting.retryCount == restoring.retryCount,
          "Idle tick reset restore progress or counted a retry");
#endif
    check(count(Event::RestoreGuardTry) == 1 && !pwr_status, "Retried busy guard before cadence");
    radioHalBusy = fifoBusy = rf2Active = false;
    advance(1);
    checkWake(mode);
    check(pendingInet && !restoreGuardHeld, "Restore waited on queue or leaked guard");
    ordered({Event::RestoreGuardAcquire, Event::Cpu, Event::RestoreGuardRelease,
             Event::RestoreGuardAcquire, Event::PowerOn, Event::RestoreGuardRelease,
             Event::Init});
    check(count(Event::Cpu) == 2 && count(Event::RestoreGuardAcquire) == count(Event::RestoreGuardRelease),
          "Restore repeated clock change or leaked a guard");
}

void radioGuardRailRetry()
{
    begin(MODE_B);
    contendAfterRail = true;
    servicePower();
    checkWake(MODE_B);
    check(count(Event::RailAttempt) == railCount && count(Event::PowerOn) == 1 &&
          count(Event::Cpu) == 2 && radioHalBusy && !restoreGuardHeld,
          "Radio contention during PMU I2C blocked restoration or repeated completed steps");
}

void boardRailContention()
{
    begin(MODE_B);
    simulateBoardRails = true;
    contendAfterBoardRails = true;
    servicePower();
    CHECK_POWER(RestoreB, RestoreResult, GpioBusy, Retry, 1);
    check(fw::power::isPowerSaving() && !pwr_status && !taskNetworkHandle && !taskSensorHandle &&
          count(Event::BoardRailAttempt) == 5 && !count(Event::PowerOn) &&
          count(Event::Cpu) == 2 && !restoreGuardHeld,
          "GPIO restored while radio busy after board rail I2C");
    ordered({Event::RestoreGuardAcquire, Event::Cpu, Event::RestoreGuardRelease,
             Event::BoardRailAttempt, Event::BoardRailAttempt, Event::BoardRailAttempt,
             Event::BoardRailAttempt, Event::BoardRailAttempt, Event::RestoreGuardTry});

    advance(999);
    check(count(Event::BoardRailAttempt) == 5 && !pwr_status, "Retried board power before cadence");
    radioHalBusy = false;
    advance(1);
    checkWake(MODE_B);
    check(count(Event::BoardRailAttempt) == 5 && count(Event::Cpu) == 2, "Repeated board rails or CPU during GPIO retry");
}

void boardRailFailure()
{
    begin(MODE_B);
    simulateBoardRails = true;
    failedBoardRail = 2;
    servicePower();
    CHECK_POWER(RestoreB, RestoreResult, BoardRailFailed, Retry, 1);
    check(fw::power::isPowerSaving() && !pwr_status && count(Event::BoardRailAttempt) == 3 &&
          !count(Event::PowerOn) && !restoreGuardHeld,
          "Board I2C failure enabled GPIO or leaked radio guard");
    failedBoardRail = -1;
    advance(1000);
    checkWake(MODE_B);
    check(count(Event::BoardRailAttempt) == 6 && count(Event::Cpu) == 2 && count(Event::DisplayDark) == 1,
          "Board rail retry repeated a completed rail or missed GPIO");
}

const char *const eventNames[] = {
    "network_create", "sensor_create", "network_fail", "sensor_fail", "network_delete", "sensor_delete",
    "sensor_park", "sensor_resume", "sensor_init", "unpowered_sensor",
    "power_on", "power_off", "cpu_mhz", "pause", "pause_denied", "unpause", "wifi_off",
    "rail_mask", "rail_attempt", "control_on", "control_off", "light_sleep", "deep_sleep", "radio_rests", "radio_goes_on", "timer_wake", "gpio_wake", "radio_wake", "pin_back",
    "restore_guard_try", "restore_guard_acquire", "restore_guard_release", "display_on", "board_rail_attempt", "sensor_invalidate",
    "gate_close", "gate_open", "gate_denied", "pmu_lease", "pmu_release", "pmu_denied", "verify_bus", "verify_settled_bus", "restore_devices", "display_rail_off"
};
void dumpTrace()
{
    for (const auto &entry : trace)
        std::printf(" %s(%u)", eventNames[static_cast<size_t>(entry.event)], entry.value);
    std::printf("\nstate: now=%u cpu=%u power=%d save=%d net=%d sensor=%d parked=%d pause=%d\n",
                now, cpu, pwr_status, fw::power::isPowerSaving(), live(false), live(true),
                taskSensorHandle && taskSensorHandle->parked, pauseHeld);
}
void gateDenied(int mode)
{
    begin(mode);
    gateAllowed = false;
    servicePower();
    check(awake() && !gateHeld && !fw::sensor::parked() && !pauseHeld &&
          !count(Event::PowerOff) && !count(Event::SensorDelete) && !count(Event::NetworkDelete),
          "Denied I2C gate changed power or leaked a claim");
    gateAllowed = true;
    advance();
    if (mode == MODE_A)
    {
        check(gateHeld && !pwr_status, "A did not retain a committed I2C gate");
        advance();
    }
    checkWake(mode);
    ordered({Event::GateClose, Event::PowerOff, Event::VerifyBus, Event::PowerOn,
             Event::VerifySettledBus, Event::GateOpen, Event::RestoreDevices, Event::SensorInvalidate, Event::Init});
    check(!gateHeld && !pmuHeld, "Committed gate leaked after recovery");
}
void pmuDenied(int mode, bool afterGate, bool failedRead)
{
    begin(mode);
    if (failedRead)
        PMU.statusReadFailed = true;
    else if (afterGate)
        onGateClose = [] { pmuAllowed = false; };
    else
        pmuAllowed = false;
    servicePower();
    check(awake() && !gateHeld && !pauseHeld && !fw::sensor::parked() &&
          !count(Event::PowerOff) && !count(Event::NetworkDelete) && !count(Event::SensorDelete),
          "PMU lease or register failure admitted sleep");
}

void gateDeniedC()
{
    begin(MODE_C);
    gateAllowed = false;
    servicePower();
    check(awake() && !gateHeld && !pauseHeld && !count(Event::PowerOff) &&
          !count(Event::DeepSleep), "C cut power or leaked a denied admission");
}

void pmuBusyWake()
{
    begin(MODE_A);
    servicePower();
    pmuAllowed = false;
    advance();
    CHECK_POWER(RestoreA, RestoreResult, PmuRailFailed, Retry, 1);
    check(gateHeld && fw::sensor::parked() && !count(Event::SensorResume),
          "PMU busy during wake released the sensor");
    pmuAllowed = true;
    advance(1001);
    checkWake(MODE_A);
    check(count(Event::VerifyBus) == 1, "Wake verification repeated");
}

void cutFailed(int mode, bool boardFailure)
{
    begin(mode);
    if (boardFailure)
        boardOffAllowed = false;
    else
    {
        PMU.failedDisable = anyRail;
        PMU.failedRail = anyRail;
    }
    servicePower();
    check(!count(Event::LightSleep) && !count(Event::DeepSleep), "Cut failure entered sleep");
    if (!boardFailure)
    {
        check(gateHeld && !count(Event::SensorResume) && !count(Event::SensorCreate),
              "Partial cut released a worker before rail recovery");
        PMU.failedRail = -1;
        advance(1001);
    }
    check(awake() && !gateHeld && !pauseHeld && count(Event::VerifyBus) == 1 &&
          count(Event::RestoreDevices) == 1 && !count(Event::UnpoweredSensor),
          "Cut failure did not restore a ready system");
    check(!radioRests && count(Event::RadioGoesOn) == (mode != MODE_A || standbyCutsRadio), "Cut failure left the radio at rest");
}

// A cut that fails has not touched the supply of the radios. They go on at once, however
// long the rails of the sensors stay stuck.
void cutFailedStuckRail(bool button)
{
    begin(button ? MODE_A : MODE_C);
    boardOffAllowed = false;
    simulateBoardRails = true;
    failedBoardRail = 2;
#ifndef BUOY
    if (button)
    {
        curTab = 4;
        pressButton(201);
    }
    else
#endif
        servicePower();
    check(count(Event::RadioRests) == 1 && count(Event::RadioGoesOn) == 1 && !radioRests && pwr_status,
          "The radio waits for a rail that is not its own");
    ordered({Event::RadioRests, Event::RadioGoesOn, Event::VerifyBus});
    for (int i = 0; i < 20; ++i)
        advance(1001);
    check(powerSnapshotForTest().state == fw::power::State::RestoreA ||
          powerSnapshotForTest().state == fw::power::State::RestoreB, "The rail is not stuck");
}

// After a cut the radios wait for their supply, but not for ever: then they go on, and
// a setup that fails is reported and repeated.
void restoreFailsForLong(int mode)
{
    begin(mode);
    PMU.failedRail = anyRail;
    supplyStaysOff = true;
    servicePower();
    if (mode == MODE_A)
    {
        radioRests = true;
        advance();
    }
    for (int failed = 1; failed < 5; ++failed)
    {
        check(radioRests, "The radio did not wait for its supply");
        advance(1001);
    }
    check(!radioRests && count(Event::RadioGoesOn) == 1, "The radio is silent for ever");
    radioRests = true; // The next sleep counts anew.
    PMU.failedRail = -1;
    advance(1001);
    checkWake(mode);
    check(!radioRests, "The radio did not go on after the restore");
}

void resumeFailed()
{
    begin(MODE_B);
    resumeAllowed = false;
    servicePower();
    CHECK_POWER(RestoreB, RestoreResult, I2cResumeFailed, Retry, 1);
    check(gateHeld && !count(Event::RestoreDevices) && !count(Event::SensorCreate) &&
          !count(Event::NetworkCreate), "Failed admission resume released hardware consumers");
    resumeAllowed = true;
    advance(1001);
    checkWake(MODE_B);
    check(count(Event::VerifyBus) == 1 && count(Event::RestoreDevices) == 1, "Resume retry repeated one-time recovery");
}

void peripheralCallbacks()
{
    begin(MODE_A);
    servicePower();
    const auto device = fw::bus::I2cDevice::approved(0, 0x3c);
    {
        const fw::bus::I2cVendorLease lease(device, 0);
        check(!lease, "Ordinary device bypassed the parked gate");
    }
    onDelay = [] {
        const fw::bus::I2cVendorLease lease(fw::bus::I2cDevice::approved(0, 0x3c), 0);
        check(!lease, "Ordinary device acquired the bus during rail settling");
    };
    advance();
    checkWake(MODE_A);
    const fw::bus::I2cVendorLease lease(device, 0);
    check(static_cast<bool>(lease), "Ordinary device could not acquire the bus after restore");
}

void displayDisableFailed()
{
    begin(MODE_A);
    PMU.failedDisable = 1;
    PMU.failedDisableAfterWrite = true;
    servicePower();
    checkWake(MODE_A);
    check(count(Event::DisplayRailOff) == 1,
          "An attempted ALDO1 disable did not mark possible display power loss");
    ordered({Event::DisplayRailOff, Event::VerifyBus, Event::GateOpen, Event::RestoreDevices});
}

void deepCutFailed()
{
    begin(MODE_C);
    PMU.failedDisable = anyRail;
    try { servicePower(); } catch (const DeepSleep &) {}
    CHECK_POWER(Awake, EnterC, PmuRailFailed, Unchanged, 0);
    check(count(Event::DeepSleep) == 1 && PMU.rails == (idleRails | rail(anyRail)) && gateHeld,
          "Irreversible C did not attempt later rails or retain gate");
    ordered({Event::RadioRests, Event::PowerOff, Event::Rail, Event::DeepSleep});
}

void shutdownActivityAdmission()
{
    begin(MODE_A);
    servicePower();
    const auto deadline = fw::power::standbyDeadline();
    check(fw::power::shutdownActivityUnchanged(deadline), "Stable activity was rejected");
    beforeActivityLock = [] { fw::power::noteStandbyActivity(60000); };
    check(!fw::power::shutdownActivityUnchanged(deadline),
          "Activity serialized before the admission check was missed");
    fw::power::setStandbyDeadline(deadline);
    beforeActivityLock = [] {
        fw::power::noteWakeActivity(fw::power::standbyDeadline() - now);
    };
    check(!fw::power::shutdownActivityUnchanged(deadline) &&
          fw::power::standbyDeadline() == deadline && fw::power::activityPending(),
          "Pending wake with unchanged deadline was missed at admission");
}

void activityAfterGate(int mode)
{
    begin(mode);
    onGateClose = [] { fw::power::noteStandbyActivity(60000); };
    servicePower();
    check(awake() && !gateHeld && !pauseHeld && !count(Event::PowerOff) &&
          !count(Event::DeepSleep) && !count(Event::SensorDelete) &&
          !count(Event::NetworkDelete), "Activity after gate closure did not cancel admission");
}

void lateSettingsEdit(int mode, bool networkClaim)
{
    begin(mode);
    if (networkClaim)
        onNetworkState = [] { ++config.pwr_gpio; config.pwr_en = false; };
    else
        onGateClose = [] {
            onTxIdle = [] { ++config.pwr_gpio; config.pwr_en = false; };
        };
    try { servicePower(); } catch (const DeepSleep &) {}
    check(awake() && !gateHeld && !pauseHeld && networkIdle && !count(Event::PowerOff) &&
          !count(Event::NetworkDelete) && !count(Event::SensorDelete) && !count(Event::DeepSleep),
          "Late settings edit admitted a stale power control");
    const auto snap = powerSnapshotForTest();
    check(snap.reason == fw::power::Reason::ConfigChanged && snap.lastOutcome == fw::fsm::Outcome::Rejected,
          "Late settings change reason was lost");
}

// Mode A leaves a radio in use alone. A long transmit there delays the wake, no more.
void radioKeptA()
{
    begin(MODE_A);
    radioInUse = true;
    servicePower();
    check(powerSnapshotForTest().state == fw::power::State::ParkedA && !pwr_status && cpu == 80 &&
          radioSupplied() && !count(Event::RadioRests), "Mode A stopped a radio in use");
#if !defined(T_BEAM_S3_1W)
    check(controlOff, "The control pin is not the supply of this radio");
#endif
#if FW_HAS_AXP2101
    check(PMU.rails == (idleRails | headerRail | radioRail | gnssRail), "Wrong rails in Mode A");
#endif
    servicePower();
    check(fw::power::isPowerSaving() && !count(Event::PowerOn), "The radio alone ended Mode A");
    receiveRadio(); // A frame, sent or received.
    radioHalBusy = true; // And the next one.
    for (int i = 0; i < 9; ++i)
        advance(1001);
    CHECK_POWER(RestoreA, RestoreResult, ClockBusy, Retry, 9);
    check(!errorLogs, "A radio that sends is no failed restore");
    radioHalBusy = false;
    advance(1001);
    checkWake(MODE_A);
    check(!count(Event::RadioRests) && !count(Event::RadioGoesOn) && !controlOff, "The radio was disturbed");
}

// Mode B stops the CPU, so a radio in use is held but keeps its supply. What it has
// received goes first after the wake, as soon as its interrupt pin is back.
void radioKeptB()
{
    begin(MODE_B);
    radioInUse = true;
    const auto refused = [](fw::power::Reason reason) {
        const auto snap = powerSnapshotForTest();
        check(awake() && !gateHeld && !pauseHeld && networkIdle && !radioRests && !count(Event::PowerOff) &&
              !count(Event::DisplayDark) && !count(Event::NetworkDelete) && !count(Event::SensorDelete),
              "A refused rest changed something");
        check(snap.lastEvent == fw::power::Event::EnterB && snap.reason == reason &&
              snap.lastOutcome == fw::fsm::Outcome::Deferred, "The reason is not shown");
    };
    for (const RestAnswer answer : {RestAnswer::OnAir, RestAnswer::Receiving, RestAnswer::Busy})
    {
        radioAnswer = answer;
        advance(1001);
        refused(fw::power::Reason::RadioBusy);
    }
    radioAnswer = RestAnswer::Resting;
    onRadioRest = [] { pendingInet = true; }; // The last look, after which none can start.
    advance(1001);
    refused(fw::power::Reason::TxBusy);
    check(count(Event::RadioGoesOn) == 1, "The rest did not end");
    pendingInet = false;
    trace.clear();
#if FW_HAS_AXP2101
    onLightReturn = [] { check(PMU.rails == (idleRails | headerRail | radioRail), "Wrong rails in Mode B"); };
#endif
    advance(1001);
    checkWake(MODE_B);
    check(!radioRests && count(Event::RadioGoesOn) == 1, "The radio did not go on");
    ordered({Event::RadioRests, Event::PowerOff, Event::LightSleep, Event::RadioGoesOn});
    if (standbyCutsRadio)
        ordered({Event::LightSleep, Event::RadioGoesOn, Event::PowerOn});
    else
        ordered({Event::LightSleep, Event::PowerOn, Event::RadioGoesOn});
#ifdef __XTENSA__
    const auto back = [](unsigned pin) {
        return std::count_if(trace.begin(), trace.end(),
                             [&](const Entry &e) { return e.event == Event::PinBack && e.value == pin; });
    };
    check(back(0) == 1, "The button stays with the RTC");
#endif
    check(count(Event::RadioWake) == 1, "The radio cannot wake the device");
    // It has no such pin, or it has failed.
    radioReceives = false;
    trace.clear();
    fw::power::initActivity(now, 0);
    advance(1001);
    checkWake(MODE_B);
    check(!count(Event::RadioWake), "A pin that does not exist was armed");
}

// What Mode B has armed is not left for a later sleep: a device that was switched off stays
// off, and a radio that was disabled since wakes nobody.
void wakeSourcesOver()
{
    begin(MODE_B);
    radioInUse = true;
    servicePower();
    checkWake(MODE_B);
    radioInUse = false;
    trace.clear();
    fw::power::initActivity(now, 0);
    advance(1001);
    checkWake(MODE_B);
    check(count(Event::LightSleep) == 1, "No second sleep");
#ifndef BUOY
    trace.clear();
    try { shutdownFromButton(); } catch (const DeepSleep &) {}
    check(count(Event::DeepSleep) == 1 && !armed, "Something wakes a device that was switched off");
#endif
}

// A packet ends the sleep and is read. A pin that stays high, or noise without a packet, wakes
// the device twice and then only every other time.
void radioWakesB()
{
    begin(MODE_B);
    radioInUse = true;
    const auto sleep = [] {
        trace.clear();
        fw::power::initActivity(now, 0);
        const uint32_t before = now;
        advance(1001);
        check(count(Event::LightSleep) == 1, "No sleep");
        checkWake(MODE_B);
        return now - before > 2000;
    };
    for (int i = 0; i < 5; ++i)
    {
        frameInSleep = true;
        const uint32_t packets = heard;
        check(!sleep() && heard == packets + 1, "The packet did not wake the device");
        frameInSleep = false;
        if (i & 1)
            check(sleep(), "Something else ended the sleep");
    }
    radioPinStuck = radioPinHigh = true;
    check(!sleep() && !sleep(), "The first two wakes are allowed");
    int whole = 0;
    for (int i = 0; i < 10; ++i)
    {
        ++status.rxCount; // A frame from a PC says nothing about the radio.
        whole += sleep();
    }
    check(whole == 5, "A stuck pin keeps the device awake");
    radioPinStuck = radioPinHigh = false;
    frameInSleep = true;
    while (sleep())
        ;
    check(!sleep() && !sleep() && !sleep(), "A packet does not wake the device any more");
}

// The PMU holds its pin low from its first event on, such as a cable that was plugged in.
void pmuEventB()
{
#if FW_HAS_AXP2101
    begin(MODE_B);
    pmuEvent = true;
    servicePower();
    checkWake(MODE_B);
    check(!pmuEvent && pmuWakes, "The PMU cannot wake the device");
    trace.clear();
    fw::power::initActivity(now, 0);
    pmuPinStuck = true;
    advance(1001);
    checkWake(MODE_B);
    check(count(Event::LightSleep) == 1 && !pmuWakes, "A stuck pin of the PMU ends every sleep");
#endif
}

// A supply that goes needs a radio that sleeps, and the pin of such a radio wakes nobody.
void radioUnusedB()
{
    begin(MODE_B);
    servicePower();
    checkWake(MODE_B);
    check(restLevel == (standbyCutsRadio ? RadioRest::Asleep : RadioRest::Hold) && !count(Event::RadioWake) &&
          count(Event::RadioGoesOn) == 1, "Wrong rest in Mode B");
    ordered({Event::RadioRests, Event::PowerOff, Event::LightSleep, Event::PowerOn, Event::RadioGoesOn});
}

// A rail that stays off after the sleep is no reason to keep a radio waiting that never
// lost its supply.
void radioKeptRailFail()
{
    begin(MODE_B);
    radioInUse = true;
    PMU.failedRail = anyRail;
    servicePower();
    check(powerSnapshotForTest().state == fw::power::State::RestoreB && radioRests == !standbyCutsRadio,
          "The radio waits for a rail that is not its own");
    PMU.failedRail = -1;
    advance(1001);
    checkWake(MODE_B);
    check(!radioRests && count(Event::RadioGoesOn) == 1, "The radio did not go on");
}

// Which rails are on in each mode, without a radio in use.
void railsPerMode()
{
    begin(MODE_A);
    servicePower();
    check(PMU.rails == (idleRails | headerRail | gnssRail), "Wrong rails in Mode A");
    advance();
    checkWake(MODE_A);
    check(PMU.rails == 0xff, "Wrong rails after Mode A");
    trace.clear();
    config.pwr_mode = MODE_B;
    fw::power::initActivity(now, 0);
    onLightReturn = [] { check(PMU.rails == (idleRails | headerRail), "Wrong rails in Mode B"); };
    advance(1001);
    check(count(Event::LightSleep) == 1 && PMU.rails == 0xff, "Wrong rails after Mode B");
    onLightReturn = nullptr;
    config.pwr_mode = MODE_C;
    fw::power::initActivity(now, 0);
    try { advance(1001); } catch (const DeepSleep &) {}
    check(count(Event::DeepSleep) == 1 && PMU.rails == idleRails, "Wrong rails in Mode C");
}

// Another control pin feeds something else, so the radios are not asked.
void otherPinA()
{
#ifdef T_BEAM_S3_1W
    config.pwr_gpio = 17;
    begin(MODE_A);
    servicePower();
    check(!pwr_status && !count(Event::RadioRests) && radioSupplied(), "A foreign pin put the radios to rest");
    advance();
    checkWake(MODE_A);
#endif
}

// Without a radio in use the supply goes, but only while the radios rest.
void radioUnusedA([[maybe_unused]] bool button)
{
    begin(MODE_A);
    if (standbyCutsRadio)
    {
        radioAnswer = RestAnswer::Busy;
        servicePower();
        const auto snap = powerSnapshotForTest();
        check(awake() && !gateHeld && !count(Event::PowerOff) && !fw::sensor::parked() &&
              snap.lastEvent == fw::power::Event::EnterA && snap.reason == fw::power::Reason::RadioBusy &&
              snap.lastOutcome == fw::fsm::Outcome::Deferred, "A refused rest changed something");
        radioAnswer = RestAnswer::Resting;
        // The rest ends with a sleep that something else puts off.
        onRadioRest = [] { pendingInet = true; };
        advance(1001);
        check(awake() && !radioRests && count(Event::RadioGoesOn) == 1 && !count(Event::PowerOff), "The rest did not end");
        pendingInet = false;
        trace.clear();
        advance(1001);
    }
    else
        servicePower();
    check(powerSnapshotForTest().state == fw::power::State::ParkedA && radioRests == standbyCutsRadio &&
          radioSupplied() == !standbyCutsRadio, "Wrong rest in Mode A");
    if (!standbyCutsRadio)
        return;
    ordered({Event::RadioRests, Event::PowerOff});
#ifndef BUOY
    if (button)
    {
        try
        {
            curTab = 4;
            pressButton(201);
        }
        catch (const DeepSleep &) {}
        check(count(Event::DeepSleep) == 1 && radioRests && !count(Event::RadioGoesOn), "The button did not switch off");
        return;
    }
#endif
    // Switched on meanwhile, it does not wait for the end of the sleep, nor for the
    // packets, which wait for it.
    radioInUse = pendingInet = true;
    servicePower();
    pendingInet = false;
    checkWake(MODE_A);
    check(!radioRests && count(Event::RadioGoesOn) == 1, "The radio did not go on");
    ordered({Event::RadioRests, Event::PowerOff, Event::PowerOn, Event::RadioGoesOn});
}

// Whatever the radio answers, it decides before the cut. A packet that is queued just
// then, or a tracker beacon, keeps the device awake and gives the radio back.
void radioRestC(bool button, bool parked)
{
    begin(MODE_C);
    if (parked)
    {
        radioInUse = true; // So it goes on in Mode A until the button.
        config.pwr_mode = MODE_A;
        servicePower();
    }
    const auto attempt = [&] {
        trace.clear();
        try
        {
#ifndef BUOY
            if (button)
            {
                curTab = 4;
                pressButton(201);
                return;
            }
#endif
            advance(1001);
        }
        catch (const DeepSleep &) {}
    };
    const auto refused = [&](fw::power::Reason reason) {
        check(!count(Event::PowerOff) && !count(Event::DeepSleep) && !pauseHeld && gateHeld == parked &&
              fw::sensor::parked() == parked && !radioRests && !count(Event::DisplayDark) &&
              !count(Event::DisplayDarkForGood), "A refused rest changed something");
        const auto snap = powerSnapshotForTest();
        check(snap.lastEvent == (button ? fw::power::Event::Shutdown : fw::power::Event::EnterC) &&
              snap.reason == reason && snap.lastOutcome == fw::fsm::Outcome::Deferred, "The reason is not shown");
        if (button && !parked)
            servicePower(); // The sensor worker sees that it may go on.
        fw::power::initActivity(now, 0);
    };
    // Something has put the sleep off already: a rest would only cost a failed radio its frame.
    onPause = [] { timeSleep.store(now + 5000); };
    attempt();
    refused(fw::power::Reason::Activity);
    check(!count(Event::RadioRests), "A rest for a sleep that is off");
    onPause = nullptr;
    now += 5000;
    fw::power::initActivity(now, 0);
    for (const RestAnswer answer : {RestAnswer::OnAir, RestAnswer::Receiving, RestAnswer::Busy})
    {
        radioAnswer = answer;
        attempt();
        refused(fw::power::Reason::RadioBusy);
    }
    radioAnswer = RestAnswer::Resting;
    onRadioRest = [] { pendingInet = true; };
    attempt();
    refused(fw::power::Reason::TxBusy);
    check(count(Event::RadioGoesOn) == 1, "The radio did not go on");
    pendingInet = false;
    onRadioRest = [] { timeSleep.store(now + 5000); };
    attempt();
    refused(fw::power::Reason::Activity);
    now += 5000;
    fw::power::initActivity(now, 0);
    attempt();
    check(count(Event::DeepSleep) == 1 && radioRests && !pwr_status, "Did not sleep after the refusals");
    ordered({Event::RadioRests, button ? Event::DisplayDarkForGood : Event::DisplayDark, Event::PowerOff, Event::DeepSleep});
}

#ifndef BUOY
void buttonLateEdit()
{
    begin(MODE_A);
    curTab = 4;
    onTxIdle = [] { ++config.pwr_gpio; };
    try { pressButton(201); } catch (const DeepSleep &) {}
    check(!count(Event::DeepSleep) && !count(Event::PowerOff) && !gateHeld && !pauseHeld &&
          !fw::sensor::parked(), "Button accepted a GPIO change during the last TX check");
    CHECK_POWER(Awake, Shutdown, ConfigChanged, Rejected, 0);
}

void buttonPendingWake(bool duringPause)
{
    begin(MODE_A);
    servicePower();
    curTab = 4;
    if (duringPause)
    {
        fw::power::noteStandbyActivity();
        onPause = [] { receiveRadio(); };
    }
    else
        receiveRadio();
    const auto deadline = fw::power::standbyDeadline();
    trace.clear();
    try { pressButton(201); } catch (const DeepSleep &) {}
    check(fw::power::activityPending() && fw::power::standbyDeadline() == deadline &&
          !count(Event::DeepSleep) && !count(Event::PowerOff) && gateCommitted && !pauseHeld,
          "Button shut down despite a pending wake request");
    CHECK_POWER(ParkedA, Shutdown, Activity, Deferred, 0);
    advance(1001);
    checkWake(MODE_A);
}

void buttonCutFailure(bool parked)
{
    begin(MODE_A);
    radioInUse = true;
    if (parked)
        servicePower();
    trace.clear();
    boardOffAllowed = false;
    curTab = 4;
    pressButton(201);
    servicePower();
    check(awake() && !gateHeld && !pauseHeld && !count(Event::DeepSleep) &&
          count(Event::VerifyBus) == 1 && count(Event::RestoreDevices) == 1,
          "Button power failure did not complete a reversible restoration");
    check(!radioRests, "Button power failure left the radio at rest");
    ordered({Event::RadioRests, Event::RadioGoesOn, Event::VerifyBus, Event::PowerOn});
}

void buttonPmuDenied()
{
    begin(MODE_A);
    pmuAllowed = false;
    curTab = 4;
    pressButton(201);
    servicePower();
    check(awake() && !gateHeld && !pauseHeld && !count(Event::PowerOff) &&
          !count(Event::DeepSleep), "Button accepted PMU busy");
}

void buttonShutdown(bool parked, bool denied, bool change)
{
    begin(MODE_A);
    if (parked)
        servicePower();
    trace.clear();
    gateAllowed = !denied;
    if (change)
        onPause = [] { ++config.pwr_gpio; };
    curTab = 4;
    try { pressButton(201); } catch (const DeepSleep &) {}
    if (denied || change)
    {
        check(!count(Event::DeepSleep) && !count(Event::PowerOff) && !pauseHeld &&
              gateHeld == parked, "Button failed admission changed power or leaked claims");
        if (!parked)
            check(!fw::sensor::parked(), "Button left the sensor parked");
    }
    else
    {
        check(count(Event::DeepSleep) == 1 && gateHeld && !pwr_status,
              "Button did not power off with admission closed");
        check(count(Event::GateClose) == (parked ? 0 : 1), "Button nested an existing park");
    }
}
#endif

#ifdef NAWS4
enum class NawsReadiness { Online, GpioFallback, Incomplete, Busy };

void nawsAdmission(int mode, bool manual, NawsReadiness readiness)
{
    begin(mode);
    const auto network = taskNetworkHandle;
    const auto sensor = taskSensorHandle;
    pmuOnline = readiness == NawsReadiness::Online || readiness == NawsReadiness::Busy;
    powerControlReady = readiness != NawsReadiness::Incomplete;
    pmuAllowed = readiness == NawsReadiness::Online;
    pwr_status = powerControlReady;
    const bool powered = pwr_status;
    try
    {
        if (manual)
        {
            curTab = 4;
            pressButton(201);
        }
        else
            servicePower();
    }
    catch (const DeepSleep &) {}

    if (readiness == NawsReadiness::Incomplete || readiness == NawsReadiness::Busy)
    {
        check(pwr_status == powered && !fw::power::isPowerSaving() && !gateHeld && !pauseHeld &&
              !fw::sensor::parked() && !count(Event::PowerOff) && !count(Event::DeepSleep) &&
              !count(Event::LightSleep) && !count(Event::NetworkDelete) && !count(Event::SensorDelete) &&
              network == taskNetworkHandle && sensor == taskSensorHandle,
              "NAWS4 rejected readiness changed power or lost workers");
        const auto snap = powerSnapshotForTest();
        check(snap.reason == fw::power::Reason::PmuUnavailable &&
              snap.lastOutcome == fw::fsm::Outcome::Deferred, "NAWS4 unavailable reason missing");
        return;
    }

    if (manual || mode == MODE_C)
        check(count(Event::DeepSleep) == 1 && gateCommitted && !pwr_status,
              "NAWS4 did not enter deep sleep with ready power control");
    else
    {
        if (mode == MODE_A)
            advance();
        checkWake(mode);
    }
    if (readiness == NawsReadiness::GpioFallback)
        check(!count(Event::PmuLease) && !count(Event::PmuDenied),
              "NAWS4 GPIO-only fallback tried to access the unavailable PMU");
    else
        check(count(Event::PmuLease) > 0, "NAWS4 online path skipped PMU admission check");
}

bool nawsCase(const std::string &test)
{
    const bool manual = test.find("_button") != std::string::npos;
    const int mode = test.back() == 'a' ? MODE_A : test.back() == 'c' ? MODE_C : MODE_B;
    NawsReadiness readiness;
    if (test.rfind("naws_gpio_", 0) == 0)
        readiness = NawsReadiness::GpioFallback;
    else if (test.rfind("naws_online_", 0) == 0)
        readiness = NawsReadiness::Online;
    else if (test.rfind("naws_incomplete_", 0) == 0)
        readiness = NawsReadiness::Incomplete;
    else if (test.rfind("naws_busy_", 0) == 0)
        readiness = NawsReadiness::Busy;
    else
        return false;
    nawsAdmission(mode, manual, readiness);
    return true;
}
#endif
#include "wake_cases.h"

#ifdef POWER_STATUS_TEST
#include "app/power_status.h"
#include "snapshot_cases.h"
#endif

int main(int argc, char **argv)
{
    AFSKInitAct = true; // setup() has run.
    if (argc != 2) return 2;
    const std::string test = argv[1];
    fullTrace = std::getenv("POWER_TRACE") != nullptr;
    try
    {
        if (test.rfind("sensor_", 0) == 0)
            sensorAdmission(test.back() == 'a' ? MODE_A : MODE_B,
                            test.substr(7, test.size() - 9));
        else if (test == "tick_claim_a") tickClaimRace(MODE_A);
        else if (test == "tick_claim_b") tickClaimRace(MODE_B);
        else if (test == "ota_b" || test == "ota_c") updateDuringStandby(test.back() == 'b' ? MODE_B : MODE_C);
        else if (test == "normal_a") normal(MODE_A);
        else if (test == "usb_b") usbHostB();
        else if (test == "usb_late_b") usbHostLateB();
        else if (test == "usb_a") usbHostOtherModes(MODE_A);
        else if (test == "usb_c") usbHostOtherModes(MODE_C);
        else if (test == "gate_a") gateDenied(MODE_A);
        else if (test == "gate_b") gateDenied(MODE_B);
        else if (test == "gate_c") gateDeniedC();
        else if (test == "gate_pmu") pmuDenied(MODE_A, false, false);
        else if (test == "gate_pmu_b") pmuDenied(MODE_B, true, false);
        else if (test == "gate_pmu_c") pmuDenied(MODE_C, true, false);
        else if (test == "gate_pmu_read") pmuDenied(MODE_A, false, true);
        else if (test == "gate_pmu_wake") pmuBusyWake();
        else if (test == "cut_a") cutFailed(MODE_A, false);
        else if (test == "cut_b") cutFailed(MODE_B, false);
        else if (test == "cut_board_a") cutFailed(MODE_A, true);
        else if (test == "cut_board_b") cutFailed(MODE_B, true);
        else if (test == "cut_board_c") cutFailed(MODE_C, true);
        else if (test == "cut_c") deepCutFailed();
        else if (test == "cut_display") displayDisableFailed();
        else if (test == "gate_resume") resumeFailed();
        else if (test == "gate_callbacks") peripheralCallbacks();
        else if (test == "shutdown_activity") shutdownActivityAdmission();
        else if (test == "gate_activity_a") activityAfterGate(MODE_A);
        else if (test == "gate_activity_b") activityAfterGate(MODE_B);
        else if (test == "gate_activity_c") activityAfterGate(MODE_C);
        else if (test == "gate_late_config_a") lateSettingsEdit(MODE_A, false);
        else if (test == "gate_late_config_b") lateSettingsEdit(MODE_B, false);
        else if (test == "gate_late_config_c") lateSettingsEdit(MODE_C, false);
        else if (test == "gate_network_config") lateSettingsEdit(MODE_B, true);
#ifndef BUOY
        else if (test == "button_shutdown") buttonShutdown(false, false, false);
        else if (test == "button_gate") buttonShutdown(false, true, false);
        else if (test == "button_config") buttonShutdown(false, false, true);
        else if (test == "button_parked") buttonShutdown(true, false, false);
        else if (test == "button_cut") buttonCutFailure(false);
        else if (test == "button_cut_parked") buttonCutFailure(true);
        else if (test == "button_pmu") buttonPmuDenied();
        else if (test == "button_late_config") buttonLateEdit();
        else if (test == "button_wake_pending") buttonPendingWake(false);
        else if (test == "button_wake_pause") buttonPendingWake(true);
#endif
#ifdef POWER_STATUS_TEST
        else if (test == "snapshot_interleave") snapshotInterleave();
        else if (test == "snapshot_restore") snapshotRestore();
#endif
        else if (test == "normal_b") normal(MODE_B);
        else if (test == "normal_c") normalC();
        else if (test == "radio_kept_a") radioKeptA();
        else if (test == "radio_kept_b") radioKeptB();
        else if (test == "radio_unused_b") radioUnusedB();
        else if (test == "wake_sources_over") wakeSourcesOver();
        else if (test == "radio_wakes_b") radioWakesB();
        else if (test == "pmu_event_b") pmuEventB();
        else if (test == "rail_radio_kept") radioKeptRailFail();
        else if (test == "rails_per_mode") railsPerMode();
        else if (test == "radio_other_pin_a") otherPinA();
        else if (test == "radio_unused_a") radioUnusedA(false);
        else if (test == "radio_unused_button") radioUnusedA(true);
        else if (test == "radio_rest_c") radioRestC(false, false);
        else if (test == "radio_rest_button") radioRestC(true, false);
        else if (test == "radio_rest_button_parked") radioRestC(true, true);
        else if (test == "a_to_b") switchCase(MODE_A, MODE_B);
        else if (test == "a_to_c") switchCase(MODE_A, MODE_C);
        else if (test == "a_to_off") switchCase(MODE_A, -1);
        else if (test == "b_to_a") switchCase(MODE_B, MODE_A);
        else if (test == "b_to_c") switchCase(MODE_B, MODE_C);
        else if (test == "b_to_off") switchCase(MODE_B, -1);
        else if (test == "charging" || test == "inet" || test == "time_sleep") blockedWake(test);
        else if (test == "pause" || test == "network" || test == "socket") networkBlocked(test);
        else if (test == "restart_network") restartFailure("network");
        else if (test == "restart_sensor") restartFailure("sensor");
        else if (test == "restart_both") restartFailure("both");
        else if (test == "rail_a") railOrder(MODE_A);
        else if (test == "rail_b") railOrder(MODE_B);
        else if (test == "rail_long_a") restoreFailsForLong(MODE_A);
        else if (test == "rail_long_b") restoreFailsForLong(MODE_B);
        else if (test == "cut_stuck_c") cutFailedStuckRail(false);
        else if (test == "cut_stuck_button") cutFailedStuckRail(true);
        else if (test == "rail_fail_a") railFailure(MODE_A);
        else if (test == "rail_fail_b") railFailure(MODE_B);
        else if (test == "pins_a") pinsCase(MODE_A, false);
        else if (test == "pins_b") pinsCase(MODE_B, false);
        else if (test == "pin_undefined") pinsCase(MODE_A, true);
        else if (test == "manual_a") manualA();
        else if (test == "manual_b") manualB();
        else if (test == "b_wifi_disabled") wifiDisabledAtBoot();
        else if (test == "manual_retry") bootRetry(true);
        else if (test == "boot_retry") bootRetry(false);
        else if (test == "boot_aprs") radioBootRetry(false);
        else if (test == "boot_poll") radioBootRetry(true);
        else if (test == "boot_serial") optionalBootRetry(true);
        else if (test == "boot_gnss") optionalBootRetry(false);
        else if (test == "boot_disable") cancelOptionalRetry();
        else if (test == "force_pending") forcedPending();
        else if (test == "wake_pending") wakePending();
        else if (test == "busy_read") busyRead();
        else if (test == "retry_admission") retryAdmission();
        else if (test == "strict_timers") strictTimers();
        else if (test == "retry_b_activity") retryBActivity();
        else if (test == "revalidate_read") revalidateB("read");
        else if (test == "revalidate_tx") revalidateB("tx");
        else if (test == "revalidate_mode") revalidateB("mode");
        else if (test == "revalidate_off") revalidateB("off");
        else if (test == "light_error") lightError();
        else if (test == "buoy_low") buoyLow();
        else if (test == "buoy_low_c") buoyLowC(false);
        else if (test == "buoy_low_c_missing") buoyLowC(true);
        else if (test == "buoy_low_retry") buoyLowRetry();
        else if (test == "buoy_low_b_return") buoyLowBReturn();
        else if (test == "buoy_low_c_starting") buoyLowStarting();
        else if (test == "radio_a_hal") radioGuardWake(MODE_A, RestoreBlock::Hal);
        else if (test == "radio_b_hal") radioGuardWake(MODE_B, RestoreBlock::Hal);
        else if (test == "radio_a_fifo") radioGuardWake(MODE_A, RestoreBlock::Fifo);
        else if (test == "radio_b_fifo_error") radioGuardWake(MODE_B, RestoreBlock::Fifo, true);
        else if (test == "radio_b_rf2_disabled") radioGuardWake(MODE_B, RestoreBlock::Rf2);
        else if (test == "radio_rail_retry") radioGuardRailRetry();
        else if (test == "board_rail_contention") boardRailContention();
        else if (test == "board_rail_failure") boardRailFailure();
#ifdef NAWS4
        else if (test.rfind("naws_", 0) == 0)
        {
            if (!nawsCase(test))
                return 2;
        }
#endif
        else if (test.rfind("wakecase_", 0) != 0 || !wakeCase(test.substr(9))) return 2;
        check(!wakeNeedsAdcRefresh && !staleAdcPinSetup,
              "ADC pin setup must be invalidated as soon as light sleep returns");
        if (fullTrace)
            dumpTrace();
        printf("PASS %s\n", argv[1]);
        return 0;
    }
    catch (const DeepSleep &) { printf("FAIL %s: Deep sleep entered during restore\n", argv[1]); }
    catch (const std::runtime_error &error) { printf("FAIL %s: %s\n", argv[1], error.what()); }
    dumpTrace();
    return 1;
}
