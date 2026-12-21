#include <Arduino.h>
#include <driver/gpio.h>
#include <esp32-hal-periman.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>
#include "adc_driver.h"
#include "board/adc.h"
#include "board/analog_pins.h"
#include "board/bus_pins.h"
#include "bus/uart.h"

using namespace fw::board;
using fw::bus::UartPinExclusion;
using fw::bus::UartPinSet;

namespace
{
constexpr uint64_t bit(int pin) { return pin < 0 || pin >= 64 ? 0 : uint64_t{1} << pin; }
#if CONFIG_IDF_TARGET_ESP32S3
constexpr int rawPin = 10;
constexpr int secondPin = 11;
constexpr int invalidPin = 0;
#elif CONFIG_IDF_TARGET_ESP32
constexpr int rawPin = 32;
constexpr int secondPin = 35;
constexpr int invalidPin = 18;
#elif CONFIG_IDF_TARGET_ESP32C3
constexpr int rawPin = 4;
constexpr int secondPin = 1;
constexpr int invalidPin = 5;
#elif CONFIG_IDF_TARGET_ESP32C6
constexpr int rawPin = 6;
constexpr int secondPin = 1;
constexpr int invalidPin = 7;
#endif

struct Binding {
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    void *bus = nullptr;
    int8_t unit = -1;
    int8_t channel = -1;
    const char *extra = nullptr;
};
Binding pins[SOC_GPIO_PIN_COUNT];
peripheral_bus_deinit_cb_t callbacks[ESP32_BUS_TYPE_MAX]{};
unsigned callbackRegistrations = 0;
unsigned foreignDetaches = 0;
unsigned modeCalls = 0;
unsigned driverCalls = 0;
unsigned configurationCalls = 0;
unsigned unitStarts = 0;
unsigned semaphoreCreates = 0;
unsigned writes = 0;
unsigned delayCalls = 0;
uint8_t lastMode[SOC_GPIO_PIN_COUNT]{};
uint8_t levels[SOC_GPIO_PIN_COUNT]{};
std::vector<char> events;
uint64_t boardReserved = bit(secondPin) | bit(batteryGatePin);
bool bootGateAvailable = true;
bool failCreate = false;
bool failRegister = false;
bool failClaim = false;
bool failClear = false;
bool failMode = false;
bool failGpioClaim = false;
bool failGateWrite = false;
bool loseAdcOnRead = false;
int loseOnIdentityCheck = -1;
bool failDriver = false;
bool loseGateOnDelay = false;
bool nestedRead = false;
bool nestedResult = true;
bool pauseDriver = false;
bool enteredDriver = false;
bool releaseDriver = false;
std::mutex rendezvousMutex;
std::condition_variable rendezvous;
std::atomic<uint64_t> uartReservations{0};
std::atomic<uint64_t> excludedPins{0};
std::atomic<uint64_t> temporaryPins{0};
uint32_t nextReading = 4321;
bool startedUnits[SOC_ADC_PERIPH_NUM]{};
thread_local char currentTask;
thread_local bool inIsr = false;
StaticSemaphore_t *ownerSemaphore = nullptr;

[[maybe_unused]] bool foreignDetach(void *) { ++foreignDetaches; return true; }
bool gpioDetach(void *) { return true; }

Binding foreignGpio(int pin)
{
    return {ESP32_BUS_TYPE_GPIO, reinterpret_cast<void *>(static_cast<uintptr_t>(pin + 1)), -1, -1, nullptr};
}

void startOwner(bool prepare = true)
{
    if (prepare)
        assert(prepareAnalogPins());
    assert(initializeAdc());
}

void assertLockHeld()
{
    assert(ownerSemaphore);
    std::lock_guard<std::mutex> lock(ownerSemaphore->mutex);
    assert(ownerSemaphore->owner == xTaskGetCurrentTaskHandle());
}

bool mapPin(uint16_t pin, adc::Channel &out)
{
#if CONFIG_IDF_TARGET_ESP32S3
    if (pin >= 1 && pin <= 20) {
        out = {pin <= 10 ? ADC_UNIT_1 : ADC_UNIT_2,
               static_cast<adc_channel_t>((pin - 1) % 10)};
        return true;
    }
#elif CONFIG_IDF_TARGET_ESP32
    if (pin == 32 || pin == 35) {
        out = {ADC_UNIT_1, pin == 32 ? ADC_CHANNEL_4 : ADC_CHANNEL_7};
        return true;
    }
#else
    #if CONFIG_IDF_TARGET_ESP32C3
    if (pin <= 4) {
#else
    if (pin <= 6) {
#endif
        out = {ADC_UNIT_1, static_cast<adc_channel_t>(pin)};
        return true;
    }
#endif
    return false;
}

void initFailure()
{
#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION
    // A foreign ADC user already owns a unit and the shared callback.
    callbacks[ESP32_BUS_TYPE_ADC_ONESHOT] = foreignDetach;
    pins[rawPin] = {ESP32_BUS_TYPE_ADC_ONESHOT, &currentTask, 0, 0, nullptr};
    assert(!initializeAdc());
    assert(callbacks[ESP32_BUS_TYPE_ADC_ONESHOT] == foreignDetach);
    assert(foreignDetaches == 0);
    pins[rawPin] = {};
    failCreate = true;
    assert(!initializeAdc());
    failCreate = false;
    failRegister = true;
    assert(!initializeAdc());
#else
    assert(!initializeAdc());
#endif
    uint32_t out = 99;
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    assert(!resumeAnalogPins());
    assert(setAdcInputs(bit(rawPin), 0));
    assert(driverCalls == 0 && modeCalls == 0);
}

void init()
{
    const bool early = batteryGatePin >= 0
#ifdef APRS_LORA_HT
        || true
#endif
        ;
    if (early)
        assert(prepareAnalogPins());
    assert(initializeAdc());
    assert(initializeAdc());
    assert(semaphoreCreates == 1 && callbackRegistrations == 1);
    assert(driverCalls == 0 && unitStarts == 0 && configurationCalls == 0);
    assert(modeCalls == (early ? 1U : 0U));
#ifdef APRS_LORA_HT
    assert(lastMode[3] == ANALOG);
    assert(pins[3].type == ESP32_BUS_TYPE_GPIO);
#endif
    if (batteryGatePin >= 0) {
        assert(lastMode[batteryGatePin] == INPUT_PULLUP);
        assert(writes == 1 && levels[batteryGatePin] == HIGH);
    }
}

void inputs()
{
    startOwner();
    uint32_t out = 99;
    assert(!readAdcMillivolts(65535, out) && out == 99);
    assert(!readAdcMillivolts(260, out) && out == 99);
    assert(!readAdcMillivolts(invalidPin, out) && out == 99);
    assert(!readAdcMillivolts(secondPin, out) && out == 99);
    if (batteryGatePin >= 0)
        assert(!readAdcMillivolts(batteryGatePin, out) && out == 99);
    assert(driverCalls == 0);
    assert(setAdcInputs(bit(rawPin), bit(rawPin)));
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    assert(setAdcInputs(bit(rawPin), 0));
    nextReading = 0;
    assert(readAdcMillivolts(rawPin, out) && out == 0);
    assert(driverCalls == 1 && configurationCalls == 1);
    nextReading = 2026;
    assert(readAdcMillivolts(rawPin, out) && out == 2026);
    assert(driverCalls == 2 && configurationCalls == 1 && unitStarts == 1);
}

void claims()
{
    startOwner();
    uint32_t out = 99;
    pins[rawPin] = foreignGpio(rawPin);
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    pins[rawPin] = {ESP32_BUS_TYPE_ADC_ONESHOT, &currentTask, 0, 0, nullptr};
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    assert(driverCalls == 0 && foreignDetaches == 0);
    pins[rawPin] = {};
    assert(readAdcMillivolts(rawPin, out));
    const Binding owned = pins[rawPin];
    assert(owned.type == ESP32_BUS_TYPE_ADC_ONESHOT && owned.bus != nullptr);
    pins[rawPin].unit ^= 1;
    assert(!readAdcMillivolts(rawPin, out));
    assert(!(excludedPins & bit(rawPin)));
    pins[rawPin] = owned;
    assert(!readAdcMillivolts(rawPin, out));
    assert(!(excludedPins & bit(rawPin)));
    ++pins[rawPin].channel;
    assert(!readAdcMillivolts(rawPin, out));
    assert(driverCalls == 1);
    pins[rawPin] = {};
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == 2 && unitStarts == 1);
    assert(setAdcInputs(bit(rawPin), 0));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_ADC_ONESHOT);
    assert(setAdcInputs(0, 0));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_INIT);
    pins[rawPin] = foreignGpio(rawPin);
    assert(!readAdcMillivolts(rawPin, out));
    assert(setAdcInputs(0, 0));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_GPIO);
    pins[rawPin] = {};
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == 3);
    assert(setAdcInputs(bit(rawPin), bit(rawPin)));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_INIT);
    assert(!readAdcMillivolts(rawPin, out));

    // Idle reservations stay active until the owner explicitly releases the binding.
    assert(setAdcInputs(bit(rawPin), 0));
    assert(readAdcMillivolts(rawPin, out));
    const unsigned beforeDetach = configurationCalls;
    {
        UartPinExclusion blocked(bit(rawPin));
        assert(!blocked);
    }
    assert(!perimanSetPinBus(rawPin, ESP32_BUS_TYPE_UART_RX, &currentTask, -1, -1));
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == beforeDetach);
    assert(setAdcInputs(0, 0));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_INIT && !(excludedPins & bit(rawPin)));
    uartReservations = bit(rawPin);
    assert(perimanSetPinBus(rawPin, ESP32_BUS_TYPE_UART_RX, &currentTask, -1, -1));
    assert(!readAdcMillivolts(rawPin, out));
    pins[rawPin] = {};
    uartReservations = 0;
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == beforeDetach + 1);

    if (batteryAdcPin >= 0) {
        assert(readAdcMillivolts(batteryAdcPin, out));
        assert(setAdcInputs(0, 0));
        assert(pins[batteryAdcPin].type == ESP32_BUS_TYPE_ADC_ONESHOT);
    }
    if (fanAdcPin >= 0) {
        assert(readAdcMillivolts(fanAdcPin, out));
        assert(setAdcInputs(0, 0));
        assert(pins[fanAdcPin].type == ESP32_BUS_TYPE_ADC_ONESHOT);
    }
}

void failures()
{
    startOwner();
    uint32_t out = 99;
    failClaim = true;
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    assert(driverCalls == 0 && pins[rawPin].type == ESP32_BUS_TYPE_INIT);
    assert(!(excludedPins & bit(rawPin)));
    failClaim = false;
    failDriver = true;
    failClear = true;
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    assert(excludedPins & bit(rawPin));
    failDriver = false;
    failClear = false;
    assert(readAdcMillivolts(rawPin, out) && out == nextReading);
    assert(configurationCalls == 2);
    failDriver = true;
    assert(!readAdcMillivolts(rawPin, out) && out == nextReading);
    failDriver = false;
    failClear = true;
    assert(setAdcInputs(0, bit(rawPin)));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_ADC_ONESHOT);
    assert(!readAdcMillivolts(rawPin, out));
    failClear = false;
    assert(setAdcInputs(0, 0));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_INIT);
    assert(readAdcMillivolts(rawPin, out));
    {
        UartPinExclusion blocked(bit(rawPin));
        assert(!blocked);
    }
    assert(setAdcInputs(0, 0));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_INIT && !(excludedPins & bit(rawPin)));
    uartReservations = bit(rawPin);
    assert(!readAdcMillivolts(rawPin, out));
    uartReservations = 0;
    assert(readAdcMillivolts(rawPin, out));
    // A non-participating owner can change periman between observations.
    // If that loss is observed, never attempt to overwrite the foreign tag.
    callbacks[ESP32_BUS_TYPE_GPIO] = foreignDetach;
    loseOnIdentityCheck = rawPin;
    out = 99;
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    assert(pins[rawPin].type == ESP32_BUS_TYPE_GPIO && foreignDetaches == 0);
    assert(setAdcInputs(0, 0));
    assert(pins[rawPin].type == ESP32_BUS_TYPE_GPIO);
    uartReservations = bit(rawPin);
    assert(!readAdcMillivolts(rawPin, out));
    uartReservations = 0;
    pins[rawPin] = {};
    loseAdcOnRead = true;
    out = 99;
    assert(!readAdcMillivolts(rawPin, out) && out == 99);
    loseAdcOnRead = false;
    pins[rawPin] = {};
    assert(readAdcMillivolts(rawPin, out));
    inIsr = true;
    assert(!readAdcMillivolts(rawPin, out));
    inIsr = false;
}

void resume()
{
    startOwner();
    uint32_t out = 99;
    assert(readAdcMillivolts(rawPin, out));
    if (batteryAdcPin >= 0)
        assert(readAdcMillivolts(batteryAdcPin, out));
    const unsigned configured = configurationCalls;
    const unsigned started = unitStarts;
    const unsigned modes = modeCalls;
    invalidateAdcAfterSleep();
    assert(resumeAnalogPins());
    assert(configurationCalls == configured && unitStarts == started);
    assert(modeCalls == modes + (batteryGatePin >= 0 ? 1U : 0U));
    assert(readAdcMillivolts(rawPin, out));
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == configured + 1 && unitStarts == started);
    if (batteryAdcPin >= 0) {
        assert(readAdcMillivolts(batteryAdcPin, out));
        assert(readAdcMillivolts(batteryAdcPin, out));
        assert(configurationCalls == configured + 2);
        pins[batteryAdcPin] = foreignGpio(batteryAdcPin);
        assert(!resumeAnalogPins());
        assert(!readBatteryMillivolts(BatteryUse::Maintenance, out));
    }
}

void firstGateFailure()
{
    if (batteryGatePin < 0)
        return;
    startOwner();
    uint32_t out = 99;
    events.clear();
    failGateWrite = true;
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out) && out == 99);
    assert(events.empty() && driverCalls == 0);
    assert(!(excludedPins & bit(batteryAdcPin)));
    failGateWrite = false;
    failDriver = true;
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out) && out == 99);
    assert((events == std::vector<char>{'H', 'D', 'R', 'L'}));
    assert(!(excludedPins & bit(batteryAdcPin)));
    failDriver = false;
    assert(readBatteryMillivolts(BatteryUse::Sensor, out));
    assert(configurationCalls == 2);
}

void resumeGateFailure()
{
    if (batteryGatePin < 0)
        return;
    startOwner();
    uint32_t out = 99;
    assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    const unsigned before = writes;
    const unsigned readsBefore = driverCalls;
    failMode = true;
    invalidateAdcAfterSleep();
    assert(!resumeAnalogPins());
    assert(writes == before);
    out = 99;
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out) && out == 99);
    assert(writes == before && driverCalls == readsBefore);
    failMode = false;
    assert(readBatteryMillivolts(BatteryUse::Sensor, out));
    assert(writes == before + 2 && driverCalls == readsBefore + 1);
    assert(levels[batteryGatePin] == LOW);
}

void directWakeRead()
{
    startOwner();
    uint32_t out = 99;
    if (batteryAdcPin >= 0)
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    else
        assert(readAdcMillivolts(rawPin, out));
    const unsigned configured = configurationCalls;
    const unsigned modes = modeCalls;
    const unsigned started = unitStarts;
    const unsigned reads = driverCalls;
    const unsigned changes = writes;
    invalidateAdcAfterSleep();
    assert(configurationCalls == configured && modeCalls == modes && driverCalls == reads && writes == changes);
    if (batteryAdcPin >= 0) {
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    } else {
        assert(readAdcMillivolts(rawPin, out));
        assert(readAdcMillivolts(rawPin, out));
    }
    assert(configurationCalls == configured + 1 && unitStarts == started);
    assert(modeCalls == modes + (batteryGatePin >= 0 ? 1U : 0U));
    assert(resumeAnalogPins());
    if (batteryAdcPin >= 0)
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    else
        assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == configured + 1 && unitStarts == started);
    assert(modeCalls == modes + (batteryGatePin >= 0 ? 1U : 0U));
}

void deferredResume()
{
    startOwner();
    uint32_t out = 99;
    assert(readAdcMillivolts(rawPin, out));
    if (batteryAdcPin >= 0)
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    const unsigned before = configurationCalls;
    const unsigned unitsBefore = unitStarts;
    pauseDriver = true;
    std::thread worker([&] { assert(readAdcMillivolts(rawPin, out)); });
    {
        std::unique_lock<std::mutex> lock(rendezvousMutex);
        rendezvous.wait(lock, [] { return enteredDriver; });
    }
    const unsigned modesBefore = modeCalls;
    const unsigned writesBefore = writes;
    const unsigned readsBefore = driverCalls;
    invalidateAdcAfterSleep();
    assert(!resumeAnalogPins());
    assert(!resumeAnalogPins());
    assert(!setAdcInputs(bit(rawPin), 0));
    assert(modeCalls == modesBefore && writes == writesBefore && driverCalls == readsBefore);
    {
        std::lock_guard<std::mutex> lock(rendezvousMutex);
        releaseDriver = true;
    }
    rendezvous.notify_all();
    worker.join();
    pauseDriver = false;
    // The earlier conversion finished while reset was pending. Its completion
    // must not make the next ADC lease reuse a stale configured channel.
    assert(configurationCalls == before);
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == before + 1);
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == before + 1 && unitStarts == unitsBefore);
    if (batteryAdcPin >= 0) {
        // The maintenance path can run before the worker resumes. Its gate
        // mode and input channel must both be restored on this first read.
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
        assert(configurationCalls == before + 2);
        assert(modeCalls == modesBefore + (batteryGatePin >= 0 ? 1U : 0U));
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
        assert(configurationCalls == before + 2);
    }
    const unsigned after = configurationCalls;
    const unsigned afterModes = modeCalls;
    assert(resumeAnalogPins());
    assert(readAdcMillivolts(rawPin, out));
    if (batteryAdcPin >= 0)
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    // The worker setup may follow maintenance without requesting another
    // channel reset for the same wake event.
    assert(configurationCalls == after && modeCalls == afterModes);

    invalidateAdcAfterSleep();
    invalidateAdcAfterSleep();
    const unsigned beforeSyncModes = modeCalls;
    const unsigned beforeSyncReads = driverCalls;
    assert(setAdcInputs(bit(rawPin), 0));
    assert(modeCalls == beforeSyncModes && driverCalls == beforeSyncReads);
    assert(readAdcMillivolts(rawPin, out));
    assert(readAdcMillivolts(rawPin, out));
    assert(configurationCalls == after + 1 && unitStarts == unitsBefore);
    if (batteryAdcPin >= 0) {
        assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
        assert(modeCalls == beforeSyncModes + (batteryGatePin >= 0 ? 1U : 0U));
        assert(configurationCalls == after + 2);
    }
}

void deferredGateResume()
{
    if (batteryGatePin < 0)
        return;
    startOwner();
    uint32_t out = 99;
    assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    const unsigned before = configurationCalls;
    const unsigned modes = modeCalls;
    pauseDriver = true;
    std::thread worker([&] { assert(readBatteryMillivolts(BatteryUse::Sensor, out)); });
    {
        std::unique_lock<std::mutex> lock(rendezvousMutex);
        rendezvous.wait(lock, [] { return enteredDriver; });
    }
    assert(levels[batteryGatePin] == HIGH);
    const unsigned writesAtReset = writes;
    invalidateAdcAfterSleep();
    assert(!resumeAnalogPins());
    assert(!resumeAnalogPins());
    assert(writes == writesAtReset && modeCalls == modes);
    {
        std::lock_guard<std::mutex> lock(rendezvousMutex);
        releaseDriver = true;
    }
    rendezvous.notify_all();
    worker.join();
    pauseDriver = false;
    assert(levels[batteryGatePin] == LOW && configurationCalls == before);
    // The completed sensor transaction lowered the gate, but the next
    // maintenance transaction must restore the gate mode before using it.
    assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    assert(configurationCalls == before + 1 && modeCalls == modes + 1);
    assert(levels[batteryGatePin] == HIGH);
    assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    assert(configurationCalls == before + 1 && modeCalls == modes + 1);
    assert(resumeAnalogPins());
    assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
    assert(configurationCalls == before + 1 && modeCalls == modes + 1);
}

void digitalInput()
{
    assert(!availableForDigitalInput(65535));
    assert(!availableForDigitalInput(260));
#if CONFIG_IDF_TARGET_ESP32S3
    assert(!availableForDigitalInput(24));
#endif
    for (int pin : {batteryAdcPin, batteryGatePin, fanAdcPin})
        if (pin >= 0)
            assert(!availableForDigitalInput(pin));
    assert(availableForDigitalInput(rawPin));
    pins[rawPin] = {ESP32_BUS_TYPE_ADC_CONT, &currentTask, 0, 0, nullptr};
    assert(!availableForDigitalInput(rawPin));
    pins[rawPin] = {ESP32_BUS_TYPE_ADC_ONESHOT, &currentTask, 0, 0, nullptr};
    assert(!availableForDigitalInput(rawPin));
    pins[rawPin] = {};
    startOwner();
    uint32_t out = 99;
    assert(readAdcMillivolts(rawPin, out));
    assert(!availableForDigitalInput(rawPin));
    assert(setAdcInputs(0, 0));
    assert(availableForDigitalInput(rawPin));
    pins[rawPin] = foreignGpio(rawPin);
    assert(availableForDigitalInput(rawPin));
}

void overlap()
{
    startOwner();
    pauseDriver = true;
    uint32_t first = 0;
    std::thread worker([&] { assert(readAdcMillivolts(rawPin, first)); });
    {
        std::unique_lock<std::mutex> lock(rendezvousMutex);
        rendezvous.wait(lock, [] { return enteredDriver; });
    }
    assert(!perimanClearPinBus(rawPin));
    UartPinExclusion blocked(bit(rawPin));
    assert(!blocked);
    uint32_t second = 99;
    assert(!readAdcMillivolts(rawPin, second) && second == 99);
    assert(!setAdcInputs(0, 0));
    assert(!resumeAnalogPins());
    assert(driverCalls == 1);
    {
        std::lock_guard<std::mutex> lock(rendezvousMutex);
        releaseDriver = true;
    }
    rendezvous.notify_all();
    worker.join();
    assert(first == nextReading && excludedPins == bit(rawPin) && temporaryPins == 0);
    pauseDriver = false;
    nestedRead = true;
    assert(readAdcMillivolts(rawPin, second));
    assert(!nestedResult && driverCalls == 2);
    assert(setAdcInputs(0, 0));
    UartPinExclusion nowFree(bit(rawPin));
    assert(nowFree);
}

void battery()
{
    startOwner();
    uint32_t out = 99;
    if (batteryAdcPin < 0) {
        assert(!readBatteryMillivolts(BatteryUse::Maintenance, out) && out == 99);
        assert(!readBatteryMillivolts(BatteryUse::Sensor, out) && out == 99);
        assert(driverCalls == 0);
        return;
    }
    events.clear();
    uartReservations = bit(batteryAdcPin);
    assert(!readBatteryMillivolts(BatteryUse::Maintenance, out) && out == 99);
    assert(events.empty());
    uartReservations = 0;
    assert(readBatteryMillivolts(BatteryUse::Maintenance, out) && out == nextReading);
    if (batteryGatePin < 0) {
        assert((events == std::vector<char>{'R'}));
        return;
    }
    assert((events == std::vector<char>{'H', 'R'}));
    assert(levels[batteryGatePin] == HIGH && delayCalls == 0);
    events.clear();
    assert(readBatteryMillivolts(BatteryUse::Sensor, out));
    assert((events == std::vector<char>{'H', 'D', 'R', 'L'}));
    assert(delayCalls == 1 && levels[batteryGatePin] == LOW);
    events.clear();
    failDriver = true;
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out) && out == nextReading);
    assert((events == std::vector<char>{'H', 'D', 'R', 'L'}));
    failDriver = false;
    events.clear();
    uartReservations = bit(batteryGatePin);
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out));
    uartReservations = 0;
    {
        UartPinExclusion blocked(bit(batteryAdcPin));
        assert(!blocked);
    }
    assert(events.empty());
    assert(setAdcInputs(bit(batteryAdcPin), bit(batteryGatePin)));
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out));
    assert(events.empty());
    assert(setAdcInputs(bit(batteryAdcPin), 0));
    assert(readAdcMillivolts(batteryAdcPin, out));
    assert((events == std::vector<char>{'R'}));
    events.clear();
    loseGateOnDelay = true;
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out));
    assert((events == std::vector<char>{'H', 'D'}));
    assert(!readBatteryMillivolts(BatteryUse::Maintenance, out));
    assert(!resumeAnalogPins());
    assert((events == std::vector<char>{'H', 'D'}));
}

void earlyConflict()
{
#ifdef APRS_LORA_HT
    constexpr int earlyPin = 3;
#else
    constexpr int earlyPin = batteryGatePin;
#endif
    if (earlyPin < 0)
        return;
    pins[earlyPin] = foreignGpio(earlyPin);
    assert(!prepareAnalogPins());
    assert(modeCalls == 0 && writes == 0);
    assert(initializeAdc());
    uint32_t out = 99;
    assert(!readBatteryMillivolts(BatteryUse::Maintenance, out) && out == 99);
    assert(modeCalls == 0 && writes == 0 && driverCalls == 0);
}

void earlyFailure()
{
#ifdef APRS_LORA_HT
    constexpr int earlyPin = 3;
#else
    constexpr int earlyPin = batteryGatePin;
#endif
    if (earlyPin < 0)
        return;
    failMode = true;
    assert(!prepareAnalogPins());
    assert(pins[earlyPin].type == ESP32_BUS_TYPE_INIT);
    failMode = false;
    failGpioClaim = true;
    assert(!prepareAnalogPins());
    assert(pins[earlyPin].type == ESP32_BUS_TYPE_INIT && writes == 0);
    failGpioClaim = false;
    assert(prepareAnalogPins());
    assert(initializeAdc());
    uint32_t out = 99;
    assert(readBatteryMillivolts(BatteryUse::Maintenance, out));
}

void gateConflict()
{
    if (batteryGatePin < 0)
        return;
    assert(prepareAnalogPins());
    bootGateAvailable = false;
    assert(initializeAdc());
    events.clear();
    uint32_t out = 99;
    assert(!readBatteryMillivolts(BatteryUse::Sensor, out) && out == 99);
    assert(!resumeAnalogPins());
    assert(events.empty());
    assert(readAdcMillivolts(batteryAdcPin, out));
    assert((events == std::vector<char>{'R'}));
}
}

BaseType_t xPortInIsrContext() { return inIsr; }
TaskHandle_t xTaskGetCurrentTaskHandle() { return &currentTask; }
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    ++semaphoreCreates;
    if (failCreate)
        return nullptr;
    ownerSemaphore = storage;
    return storage;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks)
{
    assert(mutex && !inIsr && ticks <= 50);
    std::unique_lock<std::mutex> lock(mutex->mutex);
    if (!mutex->available.wait_for(lock, std::chrono::milliseconds(ticks), [&] { return mutex->owner == nullptr; }))
        return pdFALSE;
    mutex->owner = xTaskGetCurrentTaskHandle();
    return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    {
        std::lock_guard<std::mutex> lock(mutex->mutex);
        assert(mutex->owner == xTaskGetCurrentTaskHandle());
        assert(temporaryPins == 0);
        mutex->owner = nullptr;
    }
    mutex->available.notify_one();
    return pdTRUE;
}

bool perimanPinIsValid(uint8_t pin)
{
#if CONFIG_IDF_TARGET_ESP32S3
    if (pin == 24)
        return false;
#endif
    return pin < SOC_GPIO_PIN_COUNT;
}
bool perimanSetBusDeinit(peripheral_bus_type_t type, peripheral_bus_deinit_cb_t cb)
{
    if (type == ESP32_BUS_TYPE_ADC_ONESHOT) {
        ++callbackRegistrations;
        if (failRegister)
            return false;
    }
    callbacks[type] = cb;
    return true;
}
bool perimanSetPinBus(uint8_t pin, peripheral_bus_type_t type, void *bus,
                     int8_t unit, int8_t channel)
{
    assert(perimanPinIsValid(pin));
    Binding &old = pins[pin];
    if (old.type == type && old.bus == bus)
        return true;
    if (type == ESP32_BUS_TYPE_ADC_ONESHOT && failClaim)
        return false;
    if (type == ESP32_BUS_TYPE_GPIO && failGpioClaim)
        return false;
    if (type == ESP32_BUS_TYPE_INIT && failClear)
        return false;
    if (old.bus && (!callbacks[old.type] || !callbacks[old.type](old.bus)))
        return false;
    old = {type, bus, unit, channel, nullptr};
    return true;
}
void *perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type)
{
    assert(perimanPinIsValid(pin));
    return pins[pin].type == type ? pins[pin].bus : nullptr;
}
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin)
{
    assert(perimanPinIsValid(pin));
    return pins[pin].type;
}
int8_t perimanGetPinBusNum(uint8_t pin) { return pins[pin].unit; }
int8_t perimanGetPinBusChannel(uint8_t pin)
{
    const int8_t observed = pins[pin].channel;
    if (pin == loseOnIdentityCheck) {
        pins[pin] = foreignGpio(pin);
        loseOnIdentityCheck = -1;
    }
    return observed;
}
bool perimanSetPinBusExtraType(uint8_t pin, const char *extra)
{
    assert(perimanPinIsValid(pin));
    if (pins[pin].type == ESP32_BUS_TYPE_INIT)
        return false;
    pins[pin].extra = extra;
    return true;
}
const char *perimanGetPinBusExtraType(uint8_t pin) { return pins[pin].extra; }

void pinMode(uint8_t pin, uint8_t mode)
{
    assert(excludedPins & bit(pin));
    if (ownerSemaphore)
        assertLockHeld();
    ++modeCalls;
    if (failMode)
        return;
    if (pins[pin].type != ESP32_BUS_TYPE_GPIO) {
        callbacks[ESP32_BUS_TYPE_GPIO] = gpioDetach;
        if (!perimanClearPinBus(pin))
            return;
        pins[pin] = foreignGpio(pin);
    }
    lastMode[pin] = mode;
}
void digitalWrite(uint8_t pin, uint8_t value)
{
    assert(excludedPins & bit(pin));
    if (ownerSemaphore)
        assertLockHeld();
    assert(pins[pin].type == ESP32_BUS_TYPE_GPIO);
    ++writes;
    levels[pin] = value;
    events.push_back(value == HIGH ? 'H' : 'L');
}
esp_err_t gpio_config(const gpio_config_t *config)
{
    assertLockHeld();
    assert(config->pin_bit_mask == bit(batteryGatePin));
    assert(excludedPins & bit(batteryGatePin));
    assert(config->mode == GPIO_MODE_INPUT && config->pull_up_en == GPIO_PULLUP_ENABLE);
    assert(config->pull_down_en == GPIO_PULLDOWN_DISABLE && config->intr_type == GPIO_INTR_DISABLE);
    ++modeCalls;
    if (failMode)
        return ESP_ERR_INVALID_ARG;
    if constexpr (batteryGatePin >= 0)
        lastMode[batteryGatePin] = INPUT_PULLUP;
    return ESP_OK;
}
esp_err_t gpio_set_level(gpio_num_t pin, unsigned level)
{
    if (failGateWrite)
        return ESP_ERR_INVALID_ARG;
    if (ownerSemaphore && static_cast<int>(pin) == batteryGatePin && level == LOW)
        assert(excludedPins & bit(batteryAdcPin));
    digitalWrite(static_cast<uint8_t>(pin), static_cast<uint8_t>(level));
    return ESP_OK;
}
void delay(uint32_t ms)
{
    assertLockHeld();
    assert(ms == 10);
    assert(batteryGatePin >= 0 && excludedPins & bit(batteryGatePin));
    assert(excludedPins & bit(batteryAdcPin));
    ++delayCalls;
    events.push_back('D');
    if (loseGateOnDelay)
        pins[batteryGatePin] = {ESP32_BUS_TYPE_UART_RX, &currentTask, -1, -1, nullptr};
}

uint64_t fw::board::reservedAdcPins() { return boardReserved; }
bool fw::board::batteryGateAvailable() { return bootGateAvailable; }

bool UartPinSet::reserve(uint64_t mask)
{
    const uint64_t added = mask & ~pins_;
    if (!mask || added & uartReservations.load())
        return false;
    uint64_t expected = excludedPins.load();
    do {
        if (expected & added)
            return false;
    } while (!excludedPins.compare_exchange_weak(expected, expected | added));
    pins_ |= added;
    return true;
}
void UartPinSet::release(uint64_t mask)
{
    const uint64_t removed = mask & pins_;
    excludedPins.fetch_and(~removed);
    pins_ &= ~removed;
}
UartPinExclusion::UartPinExclusion(uint64_t mask)
{
    if (pins_.reserve(mask))
        temporaryPins.fetch_or(mask);
}
UartPinExclusion::~UartPinExclusion()
{
    temporaryPins.fetch_and(~pins_.mask());
    pins_.release(pins_.mask());
}

bool adc::resolve(uint16_t pin, Channel &out) { return mapPin(pin, out); }
bool adc::readChannel(Channel channel, bool configure, uint32_t &out)
{
    assertLockHeld();
    int owned = -1;
    for (int pin = 0; pin < SOC_GPIO_PIN_COUNT; ++pin) {
        const Binding &binding = pins[pin];
        if ((excludedPins & bit(pin)) && binding.type == ESP32_BUS_TYPE_ADC_ONESHOT &&
            binding.unit == channel.unit && binding.channel == channel.channel) {
            owned = pin;
            break;
        }
    }
    assert(owned >= 0);
    ++driverCalls;
    events.push_back('R');
    if (configure)
        ++configurationCalls;
    if (!startedUnits[channel.unit]) {
        assert(configure);
        startedUnits[channel.unit] = true;
        ++unitStarts;
    }
    if (nestedRead) {
        uint32_t tmp = 88;
        nestedRead = false;
        nestedResult = readAdcMillivolts(rawPin, tmp);
        assert(tmp == 88);
    }
    if (pauseDriver) {
        std::unique_lock<std::mutex> lock(rendezvousMutex);
        enteredDriver = true;
        rendezvous.notify_all();
        rendezvous.wait(lock, [] { return releaseDriver; });
    }
    if (failDriver)
        return false;
    if (loseAdcOnRead)
        pins[owned] = foreignGpio(owned);
    out = nextReading;
    return true;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    struct Test { const char *name; void (*run)(); };
    const Test tests[] = {
        {"init-fail", initFailure}, {"init", init}, {"inputs", inputs},
        {"claims", claims}, {"failures", failures}, {"resume", resume},
        {"overlap", overlap}, {"battery", battery}, {"early-conflict", earlyConflict},
        {"early-failure", earlyFailure}, {"gate-conflict", gateConflict},
        {"resume-gate-failure", resumeGateFailure}, {"first-gate-failure", firstGateFailure},
        {"digital-input", digitalInput}, {"direct-wake-read", directWakeRead},
        {"deferred-resume", deferredResume},
        {"deferred-gate-resume", deferredGateResume}
    };
    for (const Test &test : tests) {
        if (std::strcmp(argv[1], test.name) == 0) {
            test.run();
            return 0;
        }
    }
    assert(false);
}
