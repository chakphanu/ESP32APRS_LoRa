#pragma once
#include "WString.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <functional>
#include <memory>
#include <vector>

// size_t and unsigned are the same type on the ESP32.
namespace std { inline size_t min(size_t a, unsigned b) { return a < b ? a : b; } }

#define PROGMEM
#define F(text) (text)
#define PSTR(text) (text)
typedef const char *PGM_P;
#define pgm_read_byte(at) (*reinterpret_cast<const uint8_t *>(at))
#define memcpy_P memcpy
#define strlen_P strlen
#define strcpy_P strcpy
#define vsnprintf_P vsnprintf
#define log_d(...) (void)snprintf(nullptr, 0, __VA_ARGS__)
#define log_e(...) (void)snprintf(nullptr, 0, __VA_ARGS__)

struct Print
{
    virtual ~Print() = default;
    virtual size_t write(uint8_t) = 0;
    virtual size_t write(const uint8_t *, size_t size) { return size; }
};
struct Stream : Print
{
    virtual int available() = 0;
    virtual int read() = 0;
};
struct Chip { unsigned getFreeSketchSpace() { return 0x1e0000; } };
inline Chip ESP;
void ledcWrite(int pin, uint32_t duty); // only for a display with a light
inline unsigned long testTime = 0;
inline unsigned long millis() { return testTime; }
inline void delay(unsigned ms) { testTime += ms; }
#define ets_printf(...) (void)snprintf(nullptr, 0, __VA_ARGS__)

// The tests have one task.
#define ESP_IDF_VERSION_VAL(major, minor, patch) ((major) * 10000 + (minor) * 100 + (patch))
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(5, 1, 0)
using SemaphoreHandle_t = int;
constexpr int portMAX_DELAY = 0;
inline SemaphoreHandle_t xSemaphoreCreateBinary() { return 1; }
inline void xSemaphoreGive(SemaphoreHandle_t) {}
inline void xSemaphoreTake(SemaphoreHandle_t, int) {}
inline void vSemaphoreDelete(SemaphoreHandle_t) {}
inline void *xTaskGetCurrentTaskHandle() { return nullptr; }
// A task runs when the test says so.
constexpr int pdPASS = 1;
inline void (*task)(void *) = nullptr;
inline void *taskParameter = nullptr;
inline bool taskFits = true;
inline int xTaskCreate(void (*run)(void *), const char *, unsigned, void *parameter, int, void *)
{
    if (!taskFits)
        return 0;
    task = run;
    taskParameter = parameter;
    return pdPASS;
}
inline void vTaskDelete(void *) {}
inline const char *pcTaskGetTaskName(void *) { return ""; }
inline const char *pcTaskGetName(void *) { return ""; }
