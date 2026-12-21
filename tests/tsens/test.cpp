#include "board/tsens.h"
#include <Arduino.h>
#include <freertos/semphr.h>
#include <driver/temperature_sensor.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <thread>

namespace {
thread_local bool inIsr = false;
thread_local bool leaseHeld = false;
std::atomic<int> active{0};
std::atomic<bool> pauseRead{false}, enteredRead{false};
unsigned creates = 0, installs = 0, attempts = 0, reads = 0;
unsigned enables = 0, uninstallAttempts = 0, uninstalls = 0;
bool createFails = true, installed = false, enabled = false;
bool installFails = false, enableFails = false, uninstallFails = false, readFails = false;
MockSensor sensor;
float raw = 37.5f;
std::atomic<unsigned> allocations{0};
} // namespace

// Count direct heap requests in the owner and fake SDK.
extern "C" void *__real_malloc(size_t size);
extern "C" void *__real_calloc(size_t count, size_t size);
extern "C" void *__real_realloc(void *ptr, size_t size);

extern "C" void *__wrap_malloc(size_t size)
{
    ++allocations;
    return __real_malloc(size);
}

extern "C" void *__wrap_calloc(size_t count, size_t size)
{
    ++allocations;
    return __real_calloc(count, size);
}

extern "C" void *__wrap_realloc(void *ptr, size_t size)
{
    ++allocations;
    return __real_realloc(ptr, size);
}

void *operator new(size_t size)
{
    void *ptr = malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}
void *operator new[](size_t size) { return operator new(size); }
void operator delete(void *ptr) noexcept { free(ptr); }
void operator delete[](void *ptr) noexcept { free(ptr); }
void operator delete(void *ptr, size_t) noexcept { free(ptr); }
void operator delete[](void *ptr, size_t) noexcept { free(ptr); }

BaseType_t xPortInIsrContext() { return inIsr; }

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    assert(!inIsr);
    ++creates;
    return createFails ? nullptr : storage;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks)
{
    assert(mutex && !inIsr && !leaseHeld);
    assert(ticks == pdMS_TO_TICKS(25));
    leaseHeld = mutex->try_lock_for(std::chrono::milliseconds(ticks));
    return leaseHeld ? pdTRUE : pdFALSE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex && !inIsr && leaseHeld);
    leaseHeld = false;
    mutex->unlock();
    return pdTRUE;
}

static float mockConversion()
{
    assert(leaseHeld && !inIsr);
    assert(active.fetch_add(1) == 0);
    ++reads;
    enteredRead.store(true);
    while (pauseRead.load())
        std::this_thread::yield();
    --active;
    return raw;
}

float temperatureRead()
{
    return mockConversion();
}

esp_err_t temperature_sensor_install(const temperature_sensor_config_t *config,
                                     temperature_sensor_handle_t *handle)
{
    assert(leaseHeld && !inIsr && !installed);
    assert(config->range_min == -10 && config->range_max == 80);
    ++attempts;
    if (installFails)
        return ESP_FAIL;
    installed = true;
    ++installs;
    *handle = &sensor;
    return ESP_OK;
}

esp_err_t temperature_sensor_enable(temperature_sensor_handle_t handle)
{
    assert(leaseHeld && !inIsr && installed && !enabled && handle == &sensor);
    ++enables;
    if (enableFails)
        return ESP_FAIL;
    enabled = true;
    return ESP_OK;
}

esp_err_t temperature_sensor_uninstall(temperature_sensor_handle_t handle)
{
    assert(leaseHeld && !inIsr && installed && !enabled && handle == &sensor);
    ++uninstallAttempts;
    if (uninstallFails)
        return ESP_FAIL;
    installed = false;
    ++uninstalls;
    return ESP_OK;
}

esp_err_t temperature_sensor_get_celsius(temperature_sensor_handle_t handle, float *out)
{
    assert(installed && enabled && handle == &sensor);
    *out = mockConversion();
    return readFails ? ESP_FAIL : ESP_OK;
}

int main()
{
    using namespace fw::board;
    float out = -123;
    assert(!readChipTemperature(out));
    assert(!readChipTemperature(out, TemperatureUse::Telemetry));
    assert(out == -123 && creates == 0 && reads == 0);

    inIsr = true;
    assert(!initializeTsens());
    assert(creates == 0);
    inIsr = false;
    assert(!initializeTsens());
#if !(configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION) || (!CONFIG_IDF_TARGET_ESP32 && !SOC_TEMP_SENSOR_SUPPORTED)
    createFails = false;
    assert(!initializeTsens());
    assert(!readChipTemperature(out, TemperatureUse::Telemetry));
    assert(out == -123 && creates == 0 && reads == 0);
#else
    assert(creates == 1);
    createFails = false;
    assert(initializeTsens());
    assert(initializeTsens());
    assert(creates == 2 && reads == 0);
    inIsr = true;
    assert(!readChipTemperature(out, TemperatureUse::Telemetry));
    assert(out == -123 && reads == 0);
    inIsr = false;
#if CONFIG_IDF_TARGET_ESP32
    const auto monitor = TemperatureUse::Telemetry;
    assert(!readChipTemperature(out));
    assert(out == -123 && reads == 0);
#else
    const auto monitor = TemperatureUse::Monitor;
#endif

#if SOC_TEMP_SENSOR_SUPPORTED
    installFails = true;
    assert(!readChipTemperature(out, monitor));
    assert(out == -123 && attempts == 1 && installs == 0);
    installFails = false;
    enableFails = true;
    assert(!readChipTemperature(out, monitor));
    assert(out == -123 && attempts == 2 && installs == 1 && enables == 1);
    assert(uninstalls == 1 && !installed);
    uninstallFails = true;
    assert(!readChipTemperature(out, monitor));
    assert(out == -123 && attempts == 3 && installs == 2 && enables == 2);
    assert(uninstalls == 1 && installed && !enabled);
    assert(!readChipTemperature(out, monitor));
    assert(out == -123 && attempts == 3 && installs == 2 && enables == 2);
    assert(uninstalls == 1 && uninstallAttempts == 3);
    uninstallFails = false;
    enableFails = false;
#endif
    assert(readChipTemperature(out, monitor));
    assert(out == 37.5f);
#if SOC_TEMP_SENSOR_SUPPORTED
    assert(attempts == 4 && installs == 3 && enables == 3 && uninstalls == 2);
    raw = 999;
    readFails = true;
    assert(!readChipTemperature(out, monitor));
    assert(out == 37.5f);
    readFails = false;
#endif

    raw = std::numeric_limits<float>::quiet_NaN();
    assert(!readChipTemperature(out, monitor));
    assert(out == 37.5f);
    raw = std::numeric_limits<float>::infinity();
    assert(!readChipTemperature(out, TemperatureUse::Telemetry));
    assert(out == 37.5f);
    raw = -10;
    assert(readChipTemperature(out, TemperatureUse::Telemetry));
    assert(out == -10);
    raw = 42.25f;

    enteredRead = false;
    pauseRead = true;
    std::thread first([&] {
        float value = 0;
        assert(readChipTemperature(value, monitor));
        assert(value == 42.25f);
    });
    while (!enteredRead.load())
        std::this_thread::yield();
    const auto readsBeforeBusy = reads;
    assert(!readChipTemperature(out, TemperatureUse::Telemetry));
    assert(out == -10 && reads == readsBeforeBusy);
    pauseRead = false;
    first.join();

    assert(readChipTemperature(out, TemperatureUse::Telemetry));
    assert(out == 42.25f);
    const auto allocationsBeforeWarm = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        assert(readChipTemperature(out, monitor));
        assert(readChipTemperature(out, TemperatureUse::Telemetry));
        assert(out == 42.25f);
    }
    assert(allocations.load() == allocationsBeforeWarm);
    assert(creates == 2 && active == 0);
#if SOC_TEMP_SENSOR_SUPPORTED
    assert(attempts == 4 && installs == 3 && enables == 3 && uninstalls == 2);
#elif CONFIG_IDF_TARGET_ESP32
    assert(attempts == 0 && installs == 0 && enables == 0 && uninstalls == 0);
#endif
#if CONFIG_IDF_TARGET_ESP32
    assert(!readChipTemperature(out));
#endif
#endif
}
