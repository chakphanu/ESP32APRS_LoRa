#include "board/adc.h"
#include "board/analog_pins.h"
#include "board/bus_pins.h"
#include "bus/uart.h"
#include "adc_driver.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp32-hal-periman.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>

namespace fw::board
{
namespace
{
static_assert(SOC_GPIO_PIN_COUNT <= 64, "ADC pin masks must cover all GPIOs");

constexpr uint64_t pinBit(int pin)
{
    return pin >= 0 && pin < SOC_GPIO_PIN_COUNT ? uint64_t{1} << pin : 0;
}
constexpr uint64_t fixedInputs = pinBit(batteryAdcPin) | pinBit(fanAdcPin);
constexpr uint64_t gateBit = pinBit(batteryGatePin);

#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION
StaticSemaphore_t mutexStorage{};
SemaphoreHandle_t mutexHandle = nullptr;
#endif
bool initialized = false;
uint64_t boardReserved = 0;
uint64_t workerReserved = 0;
[[maybe_unused]] bool gateAvailable = false;
[[maybe_unused]] bool gateReady = false;
bus::UartPinSet claimedPins{};
uint64_t configuredPins = 0;
std::atomic<uint32_t> invalidatePending{0};

// Stable identities for periman bindings, independent of driver handle lifetime.
char pinTokens[SOC_GPIO_PIN_COUNT]{};

// Only the explicit owner release may detach a live ADC binding. Periman
// invokes this callback synchronously during clear; it must never take a lock.
std::atomic<void *> releasingBus{nullptr};
std::atomic<TaskHandle_t> releasingTask{nullptr};

class AdcLease
{
public:
    AdcLease()
    {
#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION
        // Allow one normal gated read (10 ms settling plus conversion) to finish
        // while keeping the worker's wait bounded on contention or HAL failure.
        held = initialized && !xPortInIsrContext() &&
               xSemaphoreTake(mutexHandle, pdMS_TO_TICKS(25)) == pdTRUE;
        if (held && invalidatePending.load(std::memory_order_acquire))
        {
            // Only this mutex holder consumes requests. A request made before
            // clearing the flag is covered by this invalidation; one made
            // afterwards stays pending for the next lease. Load/store avoid a
            // read-modify-write helper on targets without atomic instructions.
            invalidatePending.store(0, std::memory_order_release);
            configuredPins = 0;
            gateReady = false;
        }
#endif
    }
    ~AdcLease()
    {
#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION
        if (held)
            xSemaphoreGive(mutexHandle);
#endif
    }
    AdcLease(const AdcLease &) = delete;
    AdcLease &operator=(const AdcLease &) = delete;
    explicit operator bool() const { return held; }
private:
    bool held = false;
};

bool ownsGpio(uint8_t pin)
{
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_GPIO &&
           perimanGetPinBus(pin, ESP32_BUS_TYPE_GPIO) == &pinTokens[pin] &&
           perimanGetPinBusNum(pin) == -1 && perimanGetPinBusChannel(pin) == -1;
}

bool ownsAdc(uint8_t pin, adc::Channel channel)
{
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_ADC_ONESHOT &&
           perimanGetPinBus(pin, ESP32_BUS_TYPE_ADC_ONESHOT) == &pinTokens[pin] &&
           perimanGetPinBusNum(pin) == channel.unit &&
           perimanGetPinBusChannel(pin) == channel.channel;
}

[[maybe_unused]] bool detachAdc(void *bus)
{
    return bus && !xPortInIsrContext() && releasingBus.load() == bus &&
           releasingTask.load() == xTaskGetCurrentTaskHandle();
}

bool ownsEarlyInput(uint8_t pin)
{
#ifdef APRS_LORA_HT
    return pin == batteryAdcPin && ownsGpio(pin);
#else
    (void)pin;
    return false;
#endif
}

bool arduinoGpio(uint8_t pin)
{
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_GPIO &&
           perimanGetPinBus(pin, ESP32_BUS_TYPE_GPIO) ==
               reinterpret_cast<void *>(static_cast<uintptr_t>(pin + 1)) &&
           perimanGetPinBusNum(pin) == -1 && perimanGetPinBusChannel(pin) == -1;
}

[[maybe_unused]] bool prepareGpio(uint8_t pin, uint8_t mode)
{
    if (!perimanPinIsValid(pin))
        return false;
    if (ownsGpio(pin))
        return true;
    if (perimanGetPinBusType(pin) != ESP32_BUS_TYPE_INIT)
        return false;

    pinMode(pin, mode);
    // Arduino registers a generic GPIO identity after a successful pinMode.
    // Replace only that binding with our own unique boot-time identity.
    if (!arduinoGpio(pin))
        return false;
    if (perimanSetPinBus(pin, ESP32_BUS_TYPE_GPIO, &pinTokens[pin], -1, -1) && ownsGpio(pin))
        return true;
    // This generic GPIO tag was created by the pinMode above. Do not leave it
    // behind if the owner's distinct binding could not be installed.
    if (arduinoGpio(pin))
        perimanClearPinBus(pin);
    return false;
}

bool resolveInput(uint16_t pin, adc::Channel &channel)
{
    const uint64_t bit = pinBit(pin);
    return bit && !(bit & (boardReserved | workerReserved)) &&
           adc::resolve(pin, channel) && perimanPinIsValid(static_cast<uint8_t>(pin));
}

bool releaseClaim(uint8_t pin, adc::Channel channel)
{
    const uint64_t bit = pinBit(pin);
    configuredPins &= ~bit;
    if (!(claimedPins.mask() & bit))
        return true;
    if (ownsAdc(pin, channel))
    {
        releasingTask.store(xTaskGetCurrentTaskHandle());
        releasingBus.store(&pinTokens[pin]);
        const bool released = perimanClearPinBus(pin);
        releasingBus.store(nullptr);
        releasingTask.store(nullptr);
        if (!released)
            return false;
    }
    // A verified clear or observed ownership loss ends our UART exclusion.
    claimedPins.release(bit);
    return true;
}

bool claimInput(uint16_t pin, adc::Channel &channel)
{
    if (!resolveInput(pin, channel))
        return false;
    const uint64_t bit = pinBit(pin);
    const bool wasHeld = claimedPins.mask() & bit;
    if (!claimedPins.reserve(bit))
        return false;

    // Keep the reservation through idle periods. A UART owner must not get
    // admitted, then fail permanently because the ADC tag still occupies GPIO.
    if (ownsAdc(pin, channel))
    {
        if (wasHeld)
            return true;
        // A stale tag alone is insufficient to establish ownership.
        configuredPins &= ~bit;
        claimedPins.release(bit);
        return false;
    }
    configuredPins &= ~bit;
    if (perimanGetPinBusType(pin) != ESP32_BUS_TYPE_INIT && !ownsEarlyInput(pin))
    {
        claimedPins.release(bit);
        return false;
    }
    if (!perimanSetPinBus(pin, ESP32_BUS_TYPE_ADC_ONESHOT, &pinTokens[pin],
                          channel.unit, channel.channel) || !ownsAdc(pin, channel))
    {
        releaseClaim(pin, channel);
        return false;
    }
    return true;
}

bool readOwned(uint8_t pin, adc::Channel channel, uint32_t &out)
{
    const uint64_t bit = pinBit(pin);
    if (!(claimedPins.mask() & bit) || !ownsAdc(pin, channel))
    {
        configuredPins &= ~bit;
        return false;
    }
    const bool configure = !(configuredPins & bit);
    uint32_t result = 0;
    const bool ok = adc::readChannel(channel, configure, result);
    if (!ownsAdc(pin, channel))
    {
        configuredPins &= ~bit;
        return false;
    }
    if (!ok)
        return false;
    configuredPins |= bit;
    out = result;
    return true;
}

void cleanUpReadFailure(uint8_t pin, adc::Channel channel)
{
    // Keep a previously verified configuration across conversion timeouts.
    // A failed first read or a lost binding must not keep an unused claim.
    if (!(configuredPins & pinBit(pin)) || !ownsAdc(pin, channel))
        releaseClaim(pin, channel);
}

bool gateOwned()
{
    if constexpr (batteryGatePin < 0)
        return false;
    else
        return gateAvailable && !(workerReserved & gateBit) && ownsGpio(batteryGatePin);
}

bool restoreGateMode()
{
    gateReady = false;
    if (!gateOwned())
        return false;
    // The dedicated battery gate has no interrupt user. Reapply the original
    // INPUT_PULLUP configuration and check the hardware result after wake.
    gpio_config_t config{};
    config.pin_bit_mask = gateBit;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    gateReady = gpio_config(&config) == ESP_OK && gateOwned();
    return gateReady;
}

bool driveGate(unsigned level)
{
    if (!gateOwned() || gpio_set_level(static_cast<gpio_num_t>(batteryGatePin), level) != ESP_OK)
    {
        gateReady = false;
        return false;
    }
    return true;
}

// The caller holds either the existing permanent pin claim or a temporary
// exclusion for this check. No driver or ADC binding is started here.
bool verifyFixedInput(uint8_t pin, adc::Channel channel)
{
    if (ownsAdc(pin, channel))
        return claimedPins.mask() & pinBit(pin);
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_INIT || ownsEarlyInput(pin);
}

void discardLostClaim(uint8_t pin, adc::Channel channel)
{
    if ((claimedPins.mask() & pinBit(pin)) && !ownsAdc(pin, channel))
    {
        configuredPins &= ~pinBit(pin);
        claimedPins.release(pinBit(pin));
    }
}

bool resumeInput(int pin)
{
    if (pin < 0)
        return true;
    adc::Channel channel{};
    if (!resolveInput(pin, channel))
        return false;
    if (claimedPins.mask() & pinBit(pin))
    {
        const bool available = verifyFixedInput(pin, channel);
        discardLostClaim(pin, channel);
        return available;
    }
    bus::UartPinExclusion pins(pinBit(pin));
    return pins && verifyFixedInput(pin, channel);
}
}

bool prepareAnalogPins()
{
    if (initialized || xPortInIsrContext())
        return false;
#ifdef APRS_LORA_HT
    bus::UartPinExclusion pins(pinBit(batteryAdcPin));
    return pins && prepareGpio(batteryAdcPin, ANALOG);
#else
    if constexpr (batteryGatePin >= 0)
    {
        bus::UartPinExclusion pins(gateBit | pinBit(batteryAdcPin));
        if (!pins || !perimanPinIsValid(batteryAdcPin) ||
            perimanGetPinBusType(batteryAdcPin) != ESP32_BUS_TYPE_INIT ||
            !prepareGpio(batteryGatePin, INPUT_PULLUP))
            return false;
        gateReady = ownsGpio(batteryGatePin) &&
                    gpio_set_level(static_cast<gpio_num_t>(batteryGatePin), HIGH) == ESP_OK;
        return gateReady;
    }
    return true;
#endif
}

bool initializeAdc()
{
#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION
    if (initialized)
        return true;
    if (xPortInIsrContext())
        return false;

    // Both supported Arduino versions have one deinit callback per bus type.
    // Do not replace it if another ADC oneshot owner is already active.
    for (uint8_t pin = 0; pin < SOC_GPIO_PIN_COUNT; ++pin)
        if (perimanPinIsValid(pin) && perimanGetPinBusType(pin) == ESP32_BUS_TYPE_ADC_ONESHOT)
            return false;

    if (!mutexHandle)
        mutexHandle = xSemaphoreCreateMutexStatic(&mutexStorage);
    if (!mutexHandle || !perimanSetBusDeinit(ESP32_BUS_TYPE_ADC_ONESHOT, detachAdc))
        return false;
    boardReserved = reservedAdcPins();
    gateAvailable = batteryGateAvailable();
    initialized = true;
    return true;
#else
    return false;
#endif
}

bool readAdcMillivolts(uint16_t pin, uint32_t &out)
{
    AdcLease lock;
    if (!lock || !pinBit(pin))
        return false;
    adc::Channel channel{};
    if (!claimInput(pin, channel))
        return false;
    const bool ok = readOwned(pin, channel, out);
    if (!ok)
        cleanUpReadFailure(pin, channel);
    return ok;
}

bool readBatteryMillivolts(BatteryUse use, uint32_t &out)
{
    if constexpr (batteryAdcPin < 0)
        return false;
    if constexpr (batteryGatePin < 0)
        return readAdcMillivolts(batteryAdcPin, out);

    AdcLease lock;
    if (!lock)
        return false;
    bus::UartPinExclusion pins(gateBit);
    adc::Channel channel{};
    if (!pins)
        return false;
    if (!gateOwned())
    {
        gateReady = false;
        return false;
    }
    if (!claimInput(batteryAdcPin, channel))
        return false;
    if ((!gateReady && !restoreGateMode()) || !driveGate(HIGH))
    {
        cleanUpReadFailure(batteryAdcPin, channel);
        return false;
    }

    const bool sensor = use == BatteryUse::Sensor;
    if (sensor)
        delay(10);

    uint32_t result = 0;
    const bool ok = gateOwned() && readOwned(batteryAdcPin, channel, result);
    const bool gateOk = sensor ? driveGate(LOW) : gateOwned();
    if (!gateOk)
        gateReady = false;
    if (!ok || !gateOk || !ownsAdc(batteryAdcPin, channel))
    {
        // Keep both exclusions until the sensor gate has been lowered, even
        // after a failed first conversion or an observed loss of the ADC tag.
        cleanUpReadFailure(batteryAdcPin, channel);
        return false;
    }
    out = result;
    return true;
}

void invalidateAdcAfterSleep()
{
    invalidatePending.store(1, std::memory_order_release);
}

bool resumeAnalogPins()
{
    AdcLease lock;
    if (!lock)
        return false;
    // A wake request is consumed by the first lease, possibly maintenance
    // before the worker starts. Revalidation must not invalidate it twice.
    bool batteryReady;
    if constexpr (batteryGatePin >= 0)
    {
        const uint64_t temporary = gateBit | (pinBit(batteryAdcPin) & ~claimedPins.mask());
        bus::UartPinExclusion pins(temporary);
        adc::Channel channel{};
        batteryReady = false;
        if (pins && resolveInput(batteryAdcPin, channel))
        {
            batteryReady = gateOwned() && verifyFixedInput(batteryAdcPin, channel) &&
                           (gateReady || restoreGateMode()) && driveGate(HIGH);
            discardLostClaim(batteryAdcPin, channel);
        }
        if (!batteryReady)
            gateReady = false;
    }
    else
        batteryReady = resumeInput(batteryAdcPin);
    const bool fanReady = resumeInput(fanAdcPin);
    return batteryReady && fanReady;
}

bool setAdcInputs(uint64_t requested, uint64_t reserved)
{
    // No claims exist if initialization failed or the mutex is disabled.
    if (!initialized)
        return true;
    AdcLease lock;
    if (!lock)
        return false;
    workerReserved = reserved;
    const uint64_t retained = fixedInputs | (requested & ~(boardReserved | workerReserved));
    const uint64_t unused = claimedPins.mask() & ~retained;
    for (uint8_t pin = 0; pin < SOC_GPIO_PIN_COUNT; ++pin)
    {
        if (!(unused & pinBit(pin)))
            continue;
        adc::Channel channel{};
        // The persistent exclusion is held until the verified tag is cleared.
        // Retain the exclusion and retry on a later sync if cleanup fails.
        if (adc::resolve(pin, channel))
            releaseClaim(pin, channel);
    }
    // The reservation mask is active even if a tag could not be removed.
    // Keep unsuccessful release candidates for the next snapshot update.
    return true;
}

bool availableForDigitalInput(uint16_t pin)
{
    const uint64_t bit = pinBit(pin);
    if (!bit || (bit & (fixedInputs | gateBit)) || !perimanPinIsValid(pin))
        return false;
    const auto type = perimanGetPinBusType(pin);
    return type != ESP32_BUS_TYPE_ADC_ONESHOT && type != ESP32_BUS_TYPE_ADC_CONT;
}
}
