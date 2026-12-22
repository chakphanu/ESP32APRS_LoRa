#pragma once
#include <stdint.h>
#include <stddef.h>
#include <cmath>
#include <vector>
using std::isnan;
using std::log;
using std::pow;
#define RTC_DATA_ATTR
#define ARDUINO_ISR_ATTR
#define log_d(...) ((void)0)
#define log_e(...) ((void)0)
#define pdMS_TO_TICKS(ms) (ms)
#define pdTRUE 1
#define portTICK_PERIOD_MS 1
#ifdef SENSOR_TEST_PULSE_LOCK
#include <mutex>
#define portMUX_INITIALIZER_UNLOCKED {}
using portMUX_TYPE = std::mutex;
inline void portENTER_CRITICAL(portMUX_TYPE *mux) { mux->lock(); }
inline void portENTER_CRITICAL_ISR(portMUX_TYPE *mux) { mux->lock(); }
inline void portEXIT_CRITICAL_ISR(portMUX_TYPE *mux) { mux->unlock(); }
#else
#define portMUX_INITIALIZER_UNLOCKED 0
using portMUX_TYPE = int;
extern portMUX_TYPE *pulseHookMux;
inline void portENTER_CRITICAL(portMUX_TYPE *) {}
// In single-threaded worker tests, capture the lock used by the real ISR.
inline void portENTER_CRITICAL_ISR(portMUX_TYPE *mux) { pulseHookMux = mux; }
inline void portEXIT_CRITICAL_ISR(portMUX_TYPE *) {}
#endif
extern void (*critical_exit_hook)();
inline void portEXIT_CRITICAL(portMUX_TYPE *mux) {
#ifdef SENSOR_TEST_PULSE_LOCK
    mux->unlock();
#else
    if (mux == pulseHookMux && critical_exit_hook) critical_exit_hook();
#endif
}
enum { INPUT, OUTPUT, INPUT_PULLUP, ANALOG, RISING, HIGH, LOW, ADC_11db };
struct Event {
    const char *kind;
    int bus;
    int value;
    bool locked;
    unsigned long time;
};
extern std::vector<Event> events;
extern unsigned long now_ms, stop_ms;
extern void (*delay_hook)();
extern void (*io_hook)(const char *, int);
extern bool settingsHeld;
extern bool simulatedExternalWriter;
extern bool ioUnderSettings;
inline void ioPoint(const char *name, int argument) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    if (io_hook) io_hook(name, argument);
}
struct StopTask {};
#ifdef SENSOR_TEST_ADAPTER_CLOCK
unsigned long adapterClock();
inline unsigned long millis() { return adapterClock(); }
#else
inline unsigned long millis() { return now_ms; }
#endif
inline unsigned long micros() { return static_cast<uint32_t>(millis() * 1000UL); }
inline void delay(unsigned long ms) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    now_ms += ms;
}
inline void vTaskDelay(unsigned long ms) {
    delay(ms);
    if (delay_hook) delay_hook();
    if (stop_ms && now_ms >= stop_ms) throw StopTask{};
}
struct Semaphore {
    int bus;
    bool held = false;
    bool available = true;
};
using SemaphoreHandle_t = Semaphore *;
inline unsigned publicationTakes = 0;
inline void (*beforePublicationTake)() = nullptr;
inline int xSemaphoreTake(SemaphoreHandle_t sem, unsigned long timeout) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    if (sem->bus >= 0)
        events.push_back({"take", sem->bus, static_cast<int>(timeout), sem->held, millis()});
    else {
        ++publicationTakes;
        if (beforePublicationTake) {
            const auto hook = beforePublicationTake;
            beforePublicationTake = nullptr;
            hook();
        }
    }
    if (sem->held || !sem->available) return 0;
    sem->held = true;
    return pdTRUE;
}
inline void xSemaphoreGive(SemaphoreHandle_t sem) {
    if (sem->bus >= 0)
        events.push_back({"give", sem->bus, 0, sem->held, millis()});
    sem->held = false;
}
inline void pinMode(int pin, int mode) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    events.push_back({"pin.mode", pin, mode, false, millis()});
}
inline void digitalWrite(int pin, int level) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    events.push_back({"write", pin, level, false, millis()});
}
inline bool digitalRead(int) { return true; }
inline void analogReadResolution(int) {}
inline void analogSetAttenuation(int) {}
inline int analogReadMilliVolts(int pin) {
    events.push_back({"adc", pin, 0, false, millis()});
    ioPoint("adc", pin);
    return 1600 + pin;
}
#ifdef T_BEAM_S3_1W
#include "esp32-hal-periman.h"
#endif
inline bool ledcAttach(uint8_t pin, uint32_t freq, uint8_t bits) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    events.push_back({"ledcAttach", pin, 0, false, millis()});
#ifdef T_BEAM_S3_1W
    ++fanMock::attachCalls;
    if (fanMock::failAttach || fanMock::type == ESP32_BUS_TYPE_LEDC)
        return false;
    fanMock::replace(ESP32_BUS_TYPE_LEDC);
    fanMock::frequency = freq;
    fanMock::resolution = bits;
#else
    (void)freq;
    (void)bits;
#endif
    return true;
}
inline bool ledcWrite(uint8_t pin, uint32_t duty) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    events.push_back({"ledcWrite", pin, static_cast<int>(duty), false, millis()});
#ifdef T_BEAM_S3_1W
    ++fanMock::writeCalls;
    if (fanMock::type != ESP32_BUS_TYPE_LEDC ||
        fanMock::writeCalls == fanMock::failWriteCall)
        return false;
    fanMock::duty = duty;
#endif
    return true;
}
inline bool ledcDetach(uint8_t pin) {
    if (settingsHeld && !simulatedExternalWriter) ioUnderSettings = true;
    events.push_back({"ledcDetach", pin, 0, false, millis()});
#ifdef T_BEAM_S3_1W
    ++fanMock::detachCalls;
    if (fanMock::type != ESP32_BUS_TYPE_LEDC)
        return false;
    fanMock::replace(ESP32_BUS_TYPE_INIT);
#endif
    return true;
}
extern void (*interrupts[64])();
inline void attachInterrupt(int pin, void (*callback)(), int) {
    if (pin >= 0 && pin < 64) interrupts[pin] = callback;
    events.push_back({"attachInterrupt", pin, 0, false, millis()});
}
inline void detachInterrupt(int pin) {
    if (pin >= 0 && pin < 64) interrupts[pin] = nullptr;
    events.push_back({"detachInterrupt", pin, 0, false, millis()});
}
struct Stream {
    virtual ~Stream() = default;
    virtual int available() { return 0; }
    virtual int read() { return -1; }
    virtual int peek() { return -1; }
    virtual size_t write(uint8_t) { return 1; }
    virtual void flush() {}
};
struct HardwareSerial : Stream {
    int channel;
    explicit HardwareSerial(int value) : channel(value) {}
    // Tells which port is behind a stream that only passes it on.
    int peek() override { return channel; }
};
extern HardwareSerial Serial0, Serial1, Serial2;
#ifndef ARDUINO_USB_CDC_ON_BOOT
#define ARDUINO_USB_CDC_ON_BOOT 0
#endif
#if ARDUINO_USB_CDC_ON_BOOT
extern HardwareSerial Serial;
#else
extern HardwareSerial &Serial;
#endif
