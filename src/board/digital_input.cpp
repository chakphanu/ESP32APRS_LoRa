#include "board/digital_input.h"
#include "board/adc.h"
#include "board/bus_pins.h"
#include "bus/uart.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp32-hal-periman.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#if !defined(CONFIG_FREERTOS_UNICORE) || !CONFIG_FREERTOS_UNICORE
#include <esp_ipc.h>
#endif
#if __has_include(<esp_private/esp_gpio_reserve.h>)
#include <esp_private/esp_gpio_reserve.h>
#endif

namespace fw::board
{
namespace
{
static_assert(SOC_GPIO_PIN_COUNT <= 64, "Digital pin masks must cover all GPIOs");

enum class PulseState : uint8_t
{
    Idle,
    Configuring,
    Attached,
    Stopping,
    ResetType
};

struct PinState
{
    PulseHandler handler;
    PulseState pulse;
    bool logic;
    bool genericTag;
};

// Worker-owned state survives worker recreation. The address of each element
// is also its distinct periman identity. The ISR never accesses these fields.
PinState states[SOC_GPIO_PIN_COUNT]{};
bus::UartPinSet claimedPins{};
bool initialized = false;
bool serviceReady = false;
uint64_t bootReserved = 0;

constexpr uint64_t pinBit(uint16_t pin)
{
    return pin < SOC_GPIO_PIN_COUNT ? uint64_t{1} << pin : 0;
}

bool validPin(uint16_t pin)
{
    return initialized && pinBit(pin) && GPIO_IS_VALID_GPIO(pin);
}

bool gpioTag(uint8_t pin, void *tag)
{
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_GPIO &&
           perimanGetPinBus(pin, ESP32_BUS_TYPE_GPIO) == tag &&
           perimanGetPinBusNum(pin) == -1 && perimanGetPinBusChannel(pin) == -1;
}

bool ownsGpio(uint8_t pin)
{
    return gpioTag(pin, &states[pin]);
}

bool arduinoGpio(uint8_t pin)
{
    return gpioTag(pin, reinterpret_cast<void *>(static_cast<uintptr_t>(pin + 1)));
}

bool retained(uint8_t pin)
{
    return claimedPins.mask() & pinBit(pin);
}

bool releaseUnusedGpio(uint8_t pin)
{
    auto &state = states[pin];
    if (state.logic || state.pulse != PulseState::Idle || !retained(pin))
        return true;
    // Only a verified tag we installed may be cleared. A failed clear leaves
    // the UART exclusion and the identity available for the next cleanup.
    const bool generic = state.genericTag && arduinoGpio(pin);
    if (ownsGpio(pin) || generic)
    {
        if (!perimanClearPinBus(pin) || ownsGpio(pin) ||
            (generic && arduinoGpio(pin)))
            return false;
    }
    state.genericTag = false;
    claimedPins.release(pinBit(pin));
    return true;
}

bool prepareGpio(uint8_t pin)
{
    const uint64_t bit = pinBit(pin);
    if (bootReserved & bit)
        return false;
    const bool wasHeld = retained(pin);
    if (!claimedPins.reserve(bit))
        return false;

    auto &state = states[pin];
    if (!availableForDigitalInput(pin)
#if __has_include(<esp_private/esp_gpio_reserve.h>)
        || esp_gpio_is_reserved(bit)
#endif
    )
    {
        releaseUnusedGpio(pin);
        return false;
    }
    if (ownsGpio(pin))
    {
        if (wasHeld)
            return true;
        // A tag without the corresponding reservation is not a valid claim.
        claimedPins.release(bit);
        return false;
    }
    if (state.logic || state.pulse != PulseState::Idle)
        return false;

    if (!(state.genericTag && arduinoGpio(pin)))
    {
        state.genericTag = false;
        if (perimanGetPinBusType(pin) != ESP32_BUS_TYPE_INIT)
        {
            releaseUnusedGpio(pin);
            return false;
        }
        pinMode(pin, INPUT);
        state.genericTag = arduinoGpio(pin);
    }
    if (state.genericTag &&
        perimanSetPinBus(pin, ESP32_BUS_TYPE_GPIO, &state, -1, -1) &&
        ownsGpio(pin))
    {
        state.genericTag = false;
        return true;
    }
    // The generic tag is ours only if we observed it immediately after
    // pinMode. Preserve that fact if rollback cannot clear it yet.
    releaseUnusedGpio(pin);
    return false;
}

bool ensureService()
{
    if (!serviceReady)
    {
        const auto result = gpio_install_isr_service(ARDUINO_ISR_FLAG);
        serviceReady = result == ESP_OK || result == ESP_ERR_INVALID_STATE;
    }
    return serviceReady;
}

bool waitForIsr()
{
#if !defined(CONFIG_FREERTOS_UNICORE) || !CONFIG_FREERTOS_UNICORE
    // The worker is pinned. The local ISR cannot be executing concurrently
    // here. On the remote core, the IPC task runs after the disabled GPIO ISR.
    return esp_ipc_call_blocking(1U - xPortGetCoreID(), [](void *) {}, nullptr) == ESP_OK;
#else
    return true;
#endif
}

bool stopPulse(uint8_t pin)
{
    auto &state = states[pin];
    if (state.pulse == PulseState::Attached)
        state.pulse = PulseState::Stopping;
    const gpio_num_t gpio = static_cast<gpio_num_t>(pin);
    if (state.pulse == PulseState::Stopping)
    {
        // A lost tag may conceal a replacement callback. Keep the claim
        // quarantined until verified removal becomes possible.
        if (!ownsGpio(pin) || gpio_intr_disable(gpio) != ESP_OK ||
            !waitForIsr() || !ownsGpio(pin) ||
            gpio_isr_handler_remove(gpio) != ESP_OK)
            return false;
        state.pulse = PulseState::ResetType;
    }
    if (state.pulse == PulseState::Configuring)
    {
        // IDF add failed before installing a handler. Disable the source,
        // but never remove a handler we did not successfully register.
        if (ownsGpio(pin) && gpio_intr_disable(gpio) != ESP_OK)
            return false;
        state.pulse = PulseState::ResetType;
    }
    if (state.pulse == PulseState::ResetType)
    {
        if (ownsGpio(pin) && gpio_set_intr_type(gpio, GPIO_INTR_DISABLE) != ESP_OK)
            return false;
        state.handler = nullptr;
        state.pulse = PulseState::Idle;
    }
    return releaseUnusedGpio(pin);
}
}

void initializeDigitalInputs()
{
    if (!initialized)
    {
        bootReserved = reservedAdcPins();
        initialized = true;
    }
}

bool attachPulseInput(uint16_t pin, PulseHandler handler)
{
    if (!validPin(pin) || !handler)
        return false;
    auto &state = states[pin];
    if (state.pulse == PulseState::Attached)
        return state.handler == handler && pulseInputReady(pin);
    if (state.pulse != PulseState::Idle && !stopPulse(pin))
        return false;
    if (!prepareGpio(pin))
        return false;
    if (!ensureService())
    {
        releaseUnusedGpio(pin);
        return false;
    }

    const gpio_num_t gpio = static_cast<gpio_num_t>(pin);
    state.pulse = PulseState::Configuring;
    if (!ownsGpio(pin) || gpio_intr_disable(gpio) != ESP_OK ||
        !ownsGpio(pin) || gpio_set_intr_type(gpio, GPIO_INTR_POSEDGE) != ESP_OK ||
        !ownsGpio(pin) || gpio_isr_handler_add(gpio, handler, nullptr) != ESP_OK)
    {
        stopPulse(pin);
        return false;
    }
    // IDF can enable the interrupt before returning from add. The sensor
    // ISR is independent of this worker-owned readiness state.
    state.handler = handler;
    state.pulse = PulseState::Attached;
    if (!ownsGpio(pin))
    {
        state.pulse = PulseState::Stopping;
        return false;
    }
    return true;
}

bool releasePulseInput(uint16_t pin)
{
    if (!initialized)
        return false;
    return !validPin(pin) || stopPulse(pin);
}

bool pulseInputReady(uint16_t pin)
{
    return validPin(pin) && retained(pin) &&
           states[pin].pulse == PulseState::Attached && ownsGpio(pin);
}

bool claimLogicInput(uint16_t pin)
{
    if (!validPin(pin) || !prepareGpio(pin))
        return false;
    states[pin].logic = true;
    return true;
}

bool releaseLogicInput(uint16_t pin)
{
    if (!initialized)
        return false;
    if (!validPin(pin))
        return true;
    states[pin].logic = false;
    return releaseUnusedGpio(pin);
}

bool readLogicInput(uint16_t pin, bool &high)
{
    if (!validPin(pin) || !retained(pin) || !states[pin].logic || !ownsGpio(pin))
        return false;
    const bool result = gpio_get_level(static_cast<gpio_num_t>(pin)) != 0;
    if (!ownsGpio(pin))
        return false;
    high = result;
    return true;
}
}
