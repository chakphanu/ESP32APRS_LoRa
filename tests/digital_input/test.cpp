#include "board/digital_input.h"
#include "board/adc.h"
#include "board/bus_pins.h"
#include "bus/uart.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp32-hal-periman.h>
#include <esp_ipc.h>
#include <cassert>
#include <cstring>

using namespace fw::board;

namespace
{
constexpr uint64_t bit(unsigned pin) { return uint64_t{1} << pin; }
constexpr uint8_t pulse = 8;
constexpr uint8_t other = 9;
constexpr uint8_t bootReserved = 10;
constexpr uint8_t fixedAdc = 14;
constexpr uint8_t sdkReserved = 20;
constexpr uint8_t uartReserved = 21;

enum Operation
{
    PinMode, SetTag, ClearTag, Install, Disable, SetRising, Add,
    Barrier, Remove, ResetType, Read, Count
};
unsigned calls[Count]{};
unsigned failures[Count]{};

struct Pin
{
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    void *tag = nullptr;
    int8_t number = -1;
    int8_t channel = -1;
    PulseHandler handler = nullptr;
    bool enabled = false;
    bool pending = false;
    bool high = false;
    gpio_int_type_t interrupt = GPIO_INTR_DISABLE;
};

Pin pins[SOC_GPIO_PIN_COUNT]{};
uint64_t excluded = bit(uartReserved);
uint64_t bootMask = bit(bootReserved);
bool service = false;
bool early = false;
bool replaceInBarrier = false;
bool replaceInAdd = false;
bool replaceInRead = false;
bool failDisableAfterAdd = false;
unsigned captures = 0;
unsigned foreignCalls = 0;
char foreignToken;

bool fail(Operation operation)
{
    ++calls[operation];
    if (!failures[operation])
        return false;
    --failures[operation];
    return true;
}

void handler(void *arg)
{
    assert(!arg);
    ++captures;
}

void foreignHandler(void *)
{
    ++foreignCalls;
}

void replaceTag(uint8_t pin)
{
    pins[pin].tag = &foreignToken;
    pins[pin].handler = foreignHandler;
}

bool reserved(uint8_t pin)
{
    return excluded & bit(pin);
}

void checkReleased(uint8_t pin)
{
    assert(!reserved(pin));
    assert(pins[pin].type == ESP32_BUS_TYPE_INIT);
    assert(!pins[pin].enabled && !pins[pin].handler);
    assert(pins[pin].interrupt == GPIO_INTR_DISABLE);
}

void checkPulse(uint8_t pin)
{
    assert(reserved(pin));
    assert(pulseInputReady(pin));
    assert(pins[pin].handler == handler && pins[pin].enabled);
    assert(pins[pin].interrupt == GPIO_INTR_POSEDGE);
}

void run(const char *scenario)
{
    if (!strcmp(scenario, "admission"))
    {
        bool high = true;
        assert(!attachPulseInput(pulse, handler));
        assert(!claimLogicInput(pulse));
        assert(!releasePulseInput(pulse));
        assert(!readLogicInput(pulse, high) && high);
        assert(calls[PinMode] == 0 && calls[Install] == 0);
        initializeDigitalInputs();
        bootMask = 0;
        initializeDigitalInputs();
        constexpr uint16_t rejected[] = {bootReserved, fixedAdc, sdkReserved,
                                         uartReserved, 22, 49, 256, 65535};
        for (auto pin : rejected)
        {
            assert(!claimLogicInput(pin));
            assert(!attachPulseInput(pin, handler));
            assert(releasePulseInput(pin));
            assert(releaseLogicInput(pin));
        }
        assert(!attachPulseInput(pulse, nullptr));
        pins[pulse].type = ESP32_BUS_TYPE_GPIO;
        pins[pulse].tag = reinterpret_cast<void *>(static_cast<uintptr_t>(pulse + 1));
        assert(!claimLogicInput(pulse));
        assert(!attachPulseInput(pulse, handler));
        assert(!reserved(pulse));
        pins[pulse].type = ESP32_BUS_TYPE_UART_RX;
        assert(!claimLogicInput(pulse));
        assert(!attachPulseInput(pulse, handler));
        assert(!reserved(pulse));
        assert(calls[PinMode] == 0 && calls[Install] == 0 && calls[ClearTag] == 0);
        return;
    }
    initializeDigitalInputs();
    if (!strcmp(scenario, "shared"))
    {
        assert(attachPulseInput(pulse, handler));
        checkPulse(pulse);
        assert(!attachPulseInput(pulse, foreignHandler));
        assert(attachPulseInput(pulse, handler));
        assert(claimLogicInput(pulse));
        assert(claimLogicInput(pulse));
        bool level = true;
        assert(readLogicInput(pulse, level) && !level);
        pins[pulse].high = true;
        assert(readLogicInput(pulse, level) && level);
        assert(calls[PinMode] == 1 && calls[Add] == 1);
        assert(releaseLogicInput(pulse));
        assert(releaseLogicInput(pulse));
        checkPulse(pulse);
        assert(calls[Remove] == 0);
        assert(claimLogicInput(pulse));
        assert(releasePulseInput(pulse));
        assert(releasePulseInput(pulse));
        assert(!pulseInputReady(pulse) && reserved(pulse));
        assert(readLogicInput(pulse, level) && level);
        assert(releaseLogicInput(pulse));
        checkReleased(pulse);
        assert(calls[Remove] == 1);
        assert(claimLogicInput(pulse));
        unsigned remove = calls[Remove];
        unsigned disable = calls[Disable];
        assert(releasePulseInput(pulse));
        assert(reserved(pulse) && calls[Remove] == remove && calls[Disable] == disable);
        assert(attachPulseInput(pulse, handler));
        checkPulse(pulse);
        assert(releasePulseInput(pulse));
        assert(releaseLogicInput(pulse));
        checkReleased(pulse);
        return;
    }
    if (!strcmp(scenario, "service"))
    {
        service = true;
        assert(attachPulseInput(pulse, handler));
        assert(attachPulseInput(other, handler));
        assert(calls[Install] == 1);
        assert(releasePulseInput(pulse));
        checkPulse(other);
        assert(releasePulseInput(other));
        return;
    }
    if (!strcmp(scenario, "service-late"))
    {
        failures[Install] = 1;
        assert(!attachPulseInput(pulse, handler));
        checkReleased(pulse);
        service = true;
        assert(attachPulseInput(pulse, handler));
        checkPulse(pulse);
        assert(attachPulseInput(other, handler));
        assert(calls[Install] == 2);
        assert(releasePulseInput(pulse));
        assert(releasePulseInput(other));
        return;
    }
    if (!strcmp(scenario, "rollback-disable-fail") ||
        !strcmp(scenario, "rollback-reset-fail") ||
        !strcmp(scenario, "rollback-clear-fail"))
    {
        failures[Add] = 1;
        if (!strcmp(scenario, "rollback-disable-fail")) failDisableAfterAdd = true;
        if (!strcmp(scenario, "rollback-reset-fail")) failures[ResetType] = 1;
        if (!strcmp(scenario, "rollback-clear-fail")) failures[ClearTag] = 1;
        assert(!attachPulseInput(pulse, handler));
        assert(!pulseInputReady(pulse) && reserved(pulse));
        assert(!pins[pulse].handler && calls[Remove] == 0);
        assert(releasePulseInput(pulse));
        checkReleased(pulse);
        assert(attachPulseInput(pulse, handler));
        checkPulse(pulse);
        assert(releasePulseInput(pulse));
        return;
    }
    if (!strcmp(scenario, "retry-generic"))
    {
        failures[SetTag] = 1;
        failures[ClearTag] = 1;
        assert(!claimLogicInput(pulse) && reserved(pulse));
        assert(claimLogicInput(pulse));
        assert(calls[PinMode] == 1);
        assert(releaseLogicInput(pulse));
        checkReleased(pulse);
        return;
    }
    if (!strcmp(scenario, "lost-during-add"))
    {
        replaceInAdd = true;
        assert(!attachPulseInput(pulse, handler));
        assert(!pulseInputReady(pulse));
        assert(!releasePulseInput(pulse) && reserved(pulse));
        assert(pins[pulse].handler == foreignHandler && calls[Remove] == 0);
        return;
    }
    if (!strcmp(scenario, "lost-during-read"))
    {
        assert(claimLogicInput(pulse));
        bool level = true;
        replaceInRead = true;
        assert(!readLogicInput(pulse, level) && level);
        assert(calls[Read] == 1);
        assert(releaseLogicInput(pulse));
        assert(!reserved(pulse) && pins[pulse].tag == &foreignToken);
        return;
    }
    if (!strcmp(scenario, "install-fail") || !strcmp(scenario, "pinmode-fail") ||
        !strcmp(scenario, "tag-fail") || !strcmp(scenario, "tag-clear-fail") ||
        !strcmp(scenario, "set-type-fail") || !strcmp(scenario, "add-fail"))
    {
        if (!strcmp(scenario, "install-fail")) failures[Install] = 1;
        if (!strcmp(scenario, "pinmode-fail")) failures[PinMode] = 1;
        if (!strcmp(scenario, "tag-fail")) failures[SetTag] = 1;
        if (!strcmp(scenario, "tag-clear-fail"))
        {
            failures[SetTag] = 1;
            failures[ClearTag] = 1;
        }
        if (!strcmp(scenario, "set-type-fail")) failures[SetRising] = 1;
        if (!strcmp(scenario, "add-fail")) failures[Add] = 1;
        assert(!attachPulseInput(pulse, handler));
        assert(!pulseInputReady(pulse));
        if (!strcmp(scenario, "tag-clear-fail"))
            assert(reserved(pulse));
        else
            checkReleased(pulse);
        assert(releasePulseInput(pulse));
        checkReleased(pulse);
        assert(attachPulseInput(pulse, handler));
        checkPulse(pulse);
        assert(releasePulseInput(pulse));
        checkReleased(pulse);
        return;
    }
    if (!strcmp(scenario, "lost-logic"))
    {
        assert(claimLogicInput(pulse));
        pins[pulse].tag = &foreignToken;
        bool level = true;
        assert(!readLogicInput(pulse, level) && level);
        assert(calls[Read] == 0);
        assert(releaseLogicInput(pulse));
        assert(!reserved(pulse) && pins[pulse].tag == &foreignToken);
        assert(calls[ClearTag] == 0 && calls[Remove] == 0);
        return;
    }
    assert(attachPulseInput(pulse, handler));
    checkPulse(pulse);
    if (!strcmp(scenario, "lost-pulse"))
    {
        const unsigned disable = calls[Disable];
        replaceTag(pulse);
        assert(!pulseInputReady(pulse));
        assert(!releasePulseInput(pulse));
        assert(!attachPulseInput(pulse, handler));
        assert(reserved(pulse));
        assert(pins[pulse].handler == foreignHandler && pins[pulse].tag == &foreignToken);
        assert(calls[Disable] == disable && calls[Remove] == 0 && calls[ClearTag] == 0);
        return;
    }
    if (!strcmp(scenario, "lost-during-barrier"))
    {
#if !CONFIG_FREERTOS_UNICORE
        replaceInBarrier = true;
        assert(!releasePulseInput(pulse));
        assert(!pulseInputReady(pulse) && reserved(pulse));
        assert(pins[pulse].handler == foreignHandler && calls[Remove] == 0);
#else
        assert(releasePulseInput(pulse));
        checkReleased(pulse);
#endif
        return;
    }
    if (!strcmp(scenario, "pending") || !strcmp(scenario, "early") ||
        !strcmp(scenario, "callbacks"))
    {
        if (!strcmp(scenario, "early"))
        {
            early = true;
            assert(attachPulseInput(other, handler));
            assert(captures == 1);
            assert(releasePulseInput(other));
        }
        if (!strcmp(scenario, "callbacks"))
        {
            assert(attachPulseInput(other, handler));
            pins[other].handler(nullptr);
            assert(captures == 1);
        }
#if !CONFIG_FREERTOS_UNICORE
        pins[pulse].pending = true;
#endif
        unsigned before = captures;
        unsigned barriers = calls[Barrier];
        assert(releasePulseInput(pulse));
        checkReleased(pulse);
#if !CONFIG_FREERTOS_UNICORE
        assert(calls[Barrier] == barriers + 1 && captures == before + 1);
#else
        assert(calls[Barrier] == barriers && captures == before);
#endif
        if (!strcmp(scenario, "callbacks"))
        {
            checkPulse(other);
            assert(releasePulseInput(other));
        }
        return;
    }
    if (!strcmp(scenario, "disable-fail")) failures[Disable] = 1;
    if (!strcmp(scenario, "barrier-fail"))
    {
#if CONFIG_FREERTOS_UNICORE
        assert(releasePulseInput(pulse));
        checkReleased(pulse);
        return;
#else
        failures[Barrier] = 1;
        pins[pulse].pending = true;
#endif
    }
    if (!strcmp(scenario, "remove-fail")) failures[Remove] = 1;
    if (!strcmp(scenario, "reset-type-fail")) failures[ResetType] = 1;
    if (!strcmp(scenario, "clear-fail")) failures[ClearTag] = 1;
    assert(!releasePulseInput(pulse));
    assert(!pulseInputReady(pulse) && reserved(pulse));
    assert(releasePulseInput(pulse));
    checkReleased(pulse);
    assert(releasePulseInput(pulse));
    assert(attachPulseInput(pulse, handler));
    checkPulse(pulse);
}
}

namespace fw::board
{
uint64_t reservedAdcPins() { return bootMask; }
bool availableForDigitalInput(uint16_t pin)
{
    return perimanPinIsValid(pin) && pin != fixedAdc &&
           pins[pin].type != ESP32_BUS_TYPE_ADC_ONESHOT;
}
}

namespace fw::bus
{
bool UartPinSet::reserve(uint64_t mask)
{
    if ((mask & ~pins_) & excluded)
        return false;
    excluded |= mask;
    pins_ |= mask;
    return true;
}
void UartPinSet::release(uint64_t mask)
{
    excluded &= ~(mask & pins_);
    pins_ &= ~mask;
}
}

bool perimanPinIsValid(uint8_t pin)
{
    return pin < SOC_GPIO_PIN_COUNT && GPIO_IS_VALID_GPIO(pin);
}
bool esp_gpio_is_reserved(uint64_t mask) { return mask & bit(sdkReserved); }
int xPortGetCoreID() { return CONFIG_FREERTOS_UNICORE ? 0 : 1; }

void pinMode(uint8_t pin, uint8_t mode)
{
    assert(mode == INPUT && reserved(pin));
    assert(pins[pin].type == ESP32_BUS_TYPE_INIT);
    if (fail(PinMode))
        return;
    pins[pin].type = ESP32_BUS_TYPE_GPIO;
    pins[pin].tag = reinterpret_cast<void *>(static_cast<uintptr_t>(pin + 1));
}
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin) { return pins[pin].type; }
void *perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type)
{
    return pins[pin].type == type ? pins[pin].tag : nullptr;
}
int8_t perimanGetPinBusNum(uint8_t pin) { return pins[pin].number; }
int8_t perimanGetPinBusChannel(uint8_t pin) { return pins[pin].channel; }
bool perimanSetPinBus(uint8_t pin, peripheral_bus_type_t type, void *tag,
                      int8_t number, int8_t channel)
{
    assert(reserved(pin) && pins[pin].type == ESP32_BUS_TYPE_GPIO);
    assert(pins[pin].tag != &foreignToken);
    if (fail(SetTag))
        return false;
    pins[pin].type = type;
    pins[pin].tag = tag;
    pins[pin].number = number;
    pins[pin].channel = channel;
    return true;
}
bool perimanClearPinBus(uint8_t pin)
{
    assert(reserved(pin) && pins[pin].tag != &foreignToken);
    assert(!pins[pin].handler && !pins[pin].enabled);
    if (fail(ClearTag))
        return false;
    pins[pin].type = ESP32_BUS_TYPE_INIT;
    pins[pin].tag = nullptr;
    return true;
}
esp_err_t gpio_install_isr_service(int flags)
{
    assert(flags == ARDUINO_ISR_FLAG);
    if (fail(Install))
        return ESP_FAIL;
    if (service)
        return ESP_ERR_INVALID_STATE;
    service = true;
    return ESP_OK;
}
esp_err_t gpio_intr_disable(gpio_num_t pin)
{
    assert(reserved(pin) && pins[pin].tag != &foreignToken);
    if (fail(Disable))
        return ESP_FAIL;
    pins[pin].enabled = false;
    return ESP_OK;
}
esp_err_t gpio_set_intr_type(gpio_num_t pin, gpio_int_type_t type)
{
    assert(reserved(pin) && pins[pin].tag != &foreignToken);
    if (fail(type == GPIO_INTR_POSEDGE ? SetRising : ResetType))
        return ESP_FAIL;
    pins[pin].interrupt = type;
    return ESP_OK;
}
esp_err_t gpio_isr_handler_add(gpio_num_t pin, PulseHandler callback, void *arg)
{
    assert(service && reserved(pin) && !pins[pin].handler);
    assert(pins[pin].interrupt == GPIO_INTR_POSEDGE && !arg);
    if (fail(Add))
    {
        if (failDisableAfterAdd)
            failures[Disable] = 1;
        return ESP_FAIL;
    }
    pins[pin].handler = callback;
    pins[pin].enabled = true;
    if (early)
        callback(arg);
    if (replaceInAdd)
        replaceTag(pin);
    return ESP_OK;
}
esp_err_t gpio_isr_handler_remove(gpio_num_t pin)
{
    assert(service && reserved(pin) && !pins[pin].enabled && !pins[pin].pending);
    assert(pins[pin].handler == handler && pins[pin].tag != &foreignToken);
    if (fail(Remove))
        return ESP_FAIL;
    pins[pin].handler = nullptr;
    return ESP_OK;
}
int gpio_get_level(gpio_num_t pin)
{
    assert(reserved(pin) && pins[pin].tag != &foreignToken);
    ++calls[Read];
    if (replaceInRead)
        pins[pin].tag = &foreignToken;
    return pins[pin].high;
}
esp_err_t esp_ipc_call_blocking(uint32_t core, void (*callback)(void *), void *arg)
{
    assert(!CONFIG_FREERTOS_UNICORE && core == 0);
    if (fail(Barrier))
        return ESP_FAIL;
    for (auto &pin : pins)
    {
        if (pin.pending)
        {
            assert(!pin.enabled && pin.handler);
            pin.handler(nullptr);
            pin.pending = false;
        }
    }
    callback(arg);
    if (replaceInBarrier)
        replaceTag(pulse);
    return ESP_OK;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    run(argv[1]);
}
