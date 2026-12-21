#include "board/tsens.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <soc/soc_caps.h>
#include <cmath>

#if SOC_TEMP_SENSOR_SUPPORTED
#include <driver/temperature_sensor.h>
#endif

namespace fw::board {
namespace {

#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION && (SOC_TEMP_SENSOR_SUPPORTED || CONFIG_IDF_TARGET_ESP32)
StaticSemaphore_t mutexStorage{};
SemaphoreHandle_t mutexHandle = nullptr;

class TsensLease
{
public:
    TsensLease()
        : held_(mutexHandle && !xPortInIsrContext() &&
                xSemaphoreTake(mutexHandle, pdMS_TO_TICKS(25)) == pdTRUE) {}
    ~TsensLease()
    {
        if (held_)
            xSemaphoreGive(mutexHandle);
    }

    TsensLease(const TsensLease &) = delete;
    TsensLease &operator=(const TsensLease &) = delete;
    explicit operator bool() const { return held_; }

private:
    bool held_;
};

#if SOC_TEMP_SENSOR_SUPPORTED
temperature_sensor_handle_t sensorHandle = nullptr;
bool sensorEnabled = false;

// Preserve the handle if cleanup fails. The next request can retry cleanup
// without installing a second driver instance.
bool discardSensor()
{
    if (temperature_sensor_uninstall(sensorHandle) != ESP_OK)
        return false;
    sensorHandle = nullptr;
    return true;
}

bool prepareSensor()
{
    if (sensorEnabled)
        return true;
    if (sensorHandle && !discardSensor())
        return false;
    const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    if (temperature_sensor_install(&config, &sensorHandle) != ESP_OK)
        return false;
    if (temperature_sensor_enable(sensorHandle) != ESP_OK)
    {
        discardSensor();
        return false;
    }
    sensorEnabled = true;
    return true;
}
#endif
#endif

} // namespace

bool initializeTsens()
{
#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION && (SOC_TEMP_SENSOR_SUPPORTED || CONFIG_IDF_TARGET_ESP32)
    if (xPortInIsrContext())
        return false;
    if (!mutexHandle)
        mutexHandle = xSemaphoreCreateMutexStatic(&mutexStorage);
    return mutexHandle != nullptr;
#else
    return false;
#endif
}

bool readChipTemperature(float &celsius, TemperatureUse use)
{
#if configUSE_MUTEXES && configSUPPORT_STATIC_ALLOCATION && (SOC_TEMP_SENSOR_SUPPORTED || CONFIG_IDF_TARGET_ESP32)
#if CONFIG_IDF_TARGET_ESP32
    if (use != TemperatureUse::Telemetry)
        return false;
#else
    (void)use;
#endif
    TsensLease lease;
    if (!lease)
        return false;

    float measured;
#if SOC_TEMP_SENSOR_SUPPORTED
    if (!prepareSensor() || temperature_sensor_get_celsius(sensorHandle, &measured) != ESP_OK)
        return false;
#else
    measured = temperatureRead();
#endif
    if (!std::isfinite(measured))
        return false;
    celsius = measured;
    return true;
#else
    (void)celsius;
    (void)use;
    return false;
#endif
}

} // namespace fw::board
