#pragma once
#include <stdint.h>

// The LEDC mock reuses the same bus address on purpose.
enum peripheral_bus_type_t {
    ESP32_BUS_TYPE_INIT,
    ESP32_BUS_TYPE_GPIO,
    ESP32_BUS_TYPE_LEDC,
};
namespace fanMock {
inline peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
inline char bus;
inline const char *tag = nullptr;
inline unsigned attachCalls = 0;
inline unsigned writeCalls = 0;
inline unsigned detachCalls = 0;
inline unsigned failWriteCall = 0;
inline bool failAttach = false;
inline bool failTag = false;
inline uint32_t frequency = 0;
inline uint8_t resolution = 0;
inline uint32_t duty = 0;

inline void replace(peripheral_bus_type_t replacement, const char *extra = nullptr)
{
    type = replacement;
    tag = extra;
}
}

inline peripheral_bus_type_t perimanGetPinBusType(uint8_t pin)
{
    return pin == 41 ? fanMock::type : ESP32_BUS_TYPE_INIT;
}

inline void *perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type)
{
    return pin == 41 && type == fanMock::type && type != ESP32_BUS_TYPE_INIT
               ? &fanMock::bus : nullptr;
}

inline const char *perimanGetPinBusExtraType(uint8_t pin)
{
    return pin == 41 ? fanMock::tag : nullptr;
}

inline bool perimanSetPinBusExtraType(uint8_t pin, const char *tag)
{
    if (pin != 41 || fanMock::type == ESP32_BUS_TYPE_INIT || fanMock::failTag)
        return false;
    fanMock::tag = tag;
    return true;
}
