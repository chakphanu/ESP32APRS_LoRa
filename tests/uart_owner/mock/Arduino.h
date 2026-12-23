#pragma once
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>

#define ESP_ARDUINO_VERSION_VAL(a,b,c) ((a)*10000+(b)*100+(c))
#define SERIAL_8N1 0x800001c
#define SOC_RX0 44
#define SOC_TX0 43
#define LP_RX0 4
#define LP_TX0 5
#define INPUT_PULLUP 1
#define INPUT 0
#define OUTPUT 2
#define LOW 0
#define HIGH 1
#define log_e(...) do {} while (0)
#define SOC_GPIO_PIN_COUNT 49
class Stream {
public:
    virtual ~Stream() = default;
    void setTimeout(unsigned long timeout) { timeoutMs = timeout; }
    unsigned long timeoutMs = 1000;
};
class HardwareSerial : public Stream {
public:
    explicit HardwareSerial(int controller) : controller(controller) {}
    void begin(uint32_t baud, uint32_t mode, int8_t rx, int8_t tx);
    void begin(uint32_t baud);
    explicit operator bool() const;
    uint32_t baudRate();
    const int controller;
    int begins = 0;

    // The receive queue of HWCDC in the core: begin() takes 256 bytes when there is none,
    // and input that does not fit is dropped.
    size_t setRxBufferSize(size_t size) {
        ++rxResizes;
        rxCapacity = rxNoMemory ? 0 : size;
        return rxCapacity;
    }
    void hostWrite(const std::string &bytes) {
        received.append(bytes, 0, std::min(bytes.size(), rxCapacity - received.size()));
    }
    size_t rxCapacity = 0;
    int rxResizes = 0;
    bool rxNoMemory = false;
    std::string received;
};
extern HardwareSerial Serial0, Serial1, Serial2, Usb;
#if ARDUINO_USB_CDC_ON_BOOT
#define Serial Usb
#else
#define Serial Serial0
#endif
void pinMode(int pin, int mode);
void digitalWrite(int pin, int level);
uint32_t millis();
