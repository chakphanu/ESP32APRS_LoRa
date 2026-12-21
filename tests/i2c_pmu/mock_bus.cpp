#include "mock_bus.h"
#include "Wire.h"
#include "esp32-hal-i2c.h"
#include "esp32-hal-periman.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <cassert>

using namespace test;

namespace {
struct Pin {
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    int8_t controller = -1;
};
Pin pins[49];
StaticSemaphore_t *mutexes[2]{};
unsigned mutexCount = 0;
int taskOne, taskTwo;
}

Bus test::buses[2]{};
bool test::probeNack = false;
unsigned test::probes = 0;
unsigned test::pmuCalls = 0;
unsigned test::voltageReads = 0;
unsigned test::percentReads = 0;
unsigned test::takeAttempts[2]{};
uint32_t test::nowMs = 0;
bool test::otherTask = false;
void (*test::probeHook)() = nullptr;
void (*test::delayHook)(unsigned long) = nullptr;
void (*test::railHook)(unsigned, bool) = nullptr;
std::vector<unsigned long> test::delays;

void test::checkHeld(unsigned controller)
{
    assert(controller < 2 && mutexes[controller]);
    assert(mutexes[controller]->holder == xTaskGetCurrentTaskHandle());
}
void test::checkClean()
{
    for (auto *mutex : mutexes)
        assert(!mutex || !mutex->holder);
}
void test::loseBus(unsigned controller)
{
    auto &bus = buses[controller];
    bus.running = false;
    pins[bus.sda] = {};
    pins[bus.scl] = {};
}

TwoWire Wire(0), Wire1(1);
bool TwoWire::begin(int sda, int scl, uint32_t clock)
{
    checkHeld(controller_);
    auto &bus = buses[controller_];
    if (bus.running) {
        ++bus.repeatedBegins;
        return true;
    }
    ++bus.starts;
    if (bus.failBegin)
        return false;
    if (bus.failBegins > 0) {
        --bus.failBegins;
        return false;
    }
    bus.running = true;
    bus.sda = sda;
    bus.scl = scl;
    bus.clock = clock;
    pins[sda] = {ESP32_BUS_TYPE_I2C_MASTER_SDA, static_cast<int8_t>(controller_)};
    pins[scl] = {ESP32_BUS_TYPE_I2C_MASTER_SCL, static_cast<int8_t>(controller_)};
    return true;
}
uint32_t TwoWire::getClock()
{
    checkHeld(controller_);
    return buses[controller_].clock;
}
void TwoWire::beginTransmission(int address)
{
    checkHeld(controller_);
    assert(address == 0x30 && buses[controller_].running);
    ++probes;
}
uint8_t TwoWire::endTransmission()
{
    checkHeld(controller_);
    if (probeHook)
        probeHook();
    return probeNack ? 2 : 0;
}
bool i2cIsInit(uint8_t controller)
{
    checkHeld(controller);
    return buses[controller].running;
}
esp_err_t i2cWrite(uint8_t, uint16_t, const uint8_t *, size_t, uint32_t)
{
    assert(false);
    return ESP_FAIL;
}
esp_err_t i2cRead(uint8_t, uint16_t, uint8_t *, size_t, uint32_t, size_t *)
{
    assert(false);
    return ESP_FAIL;
}
esp_err_t i2cWriteReadNonStop(uint8_t, uint16_t, const uint8_t *, size_t, uint8_t *, size_t,
                             uint32_t, size_t *)
{
    assert(false);
    return ESP_FAIL;
}
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin) { return pins[pin].type; }
int8_t perimanGetPinBusNum(uint8_t pin) { return pins[pin].controller; }
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    assert(mutexCount < 2);
    return mutexes[mutexCount++] = storage;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t)
{
    assert(mutex == mutexes[0] || mutex == mutexes[1]);
    ++takeAttempts[mutex == mutexes[0] ? 0 : 1];
    if (mutex->holder)
        return pdFALSE;
    mutex->holder = xTaskGetCurrentTaskHandle();
    return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex->holder == xTaskGetCurrentTaskHandle());
    mutex->holder = nullptr;
    return pdTRUE;
}
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t mutex) { return mutex->holder; }
TaskHandle_t xTaskGetCurrentTaskHandle() { return otherTask ? &taskTwo : &taskOne; }
uint32_t millis() { return test::nowMs; }
void delay(unsigned long ms)
{
    checkClean();
    delays.push_back(ms);
    if (delayHook)
        delayHook(ms);
}
