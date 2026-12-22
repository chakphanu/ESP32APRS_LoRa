// Enough of Arduino to build lib/RadioLib and lib/LibAPRS_LoRa on the host. Time,
// pins and the SPI bus belong to the simulated chips in ../test.cpp.
#pragma once
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

using byte = uint8_t;
using boolean = bool;
#define IRAM_ATTR
#define DRAM_ATTR
#define PROGMEM
#define PGM_P const char *
#define pgm_read_byte(address) (*(address))
#define pgm_read_word(address) (*(address))
#define pgm_read_dword(address) (*(address))
#define ESP_IDF_VERSION_VAL(major, minor, patch) ((major) << 16 | (minor) << 8 | (patch))
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(5, 5, 0)
#define log_d(...) ((void)0)
#define log_w(...) ((void)0)
#define log_e(...) ((void)0)
#define _BV(bit) (1U << (bit))
#define cli() ((void)0)
#define sei() ((void)0)
constexpr int DEC = 10, HEX = 16, OCT = 8, BIN = 2;
constexpr int INPUT = 0, OUTPUT = 1, LOW = 0, HIGH = 1, RISING = 1, FALLING = 2;
constexpr int VSPI = 1, HSPI = 2, FSPI = 3, MSBFIRST = 1, SPI_MODE0 = 0;

struct __FlashStringHelper;
struct Printable;
class String
{
    std::string text;

public:
    String() = default;
    String(const char *value) : text(value) {}
    String(char value) : text(1, value) {}
    String(size_t value) : text(std::to_string(value)) {}
    String(unsigned char value, int) : text(std::to_string(value)) {}
    size_t length() const { return text.size(); }
    const char *c_str() const { return text.c_str(); }
    void clear() { text.clear(); }
    String &operator+=(const String &other)
    {
        text += other.text;
        return *this;
    }
    friend String operator+(String a, const String &b) { return a += b; }
};

struct SPISettings
{
    SPISettings() = default;
    SPISettings(int, int, int) {}
};
uint8_t spiTransfer(uint8_t value);
struct SPIClass
{
    explicit SPIClass(int = 0) {}
    void begin() {}
    void begin(int, int, int) {}
    void end() {}
    void beginTransaction(const SPISettings &) {}
    void endTransaction() {}
    uint8_t transfer(uint8_t value) { return spiTransfer(value); }
};
extern SPIClass SPI;
struct Esp
{
    int getFreeHeap() { return 100000; }
};
inline Esp ESP;

uint32_t millis();
uint32_t micros();
void delay(unsigned long ms);
void delayMicroseconds(unsigned long us);
void yield();
void pinMode(int pin, int mode);
void digitalWrite(int pin, int level);
int digitalRead(int pin);
void attachInterrupt(int pin, void (*handler)(), int edge);
void detachInterrupt(int pin);
inline int digitalPinToInterrupt(int pin) { return pin; }
inline long random(long low, long) { return low; }
inline void ledcDetach(int) {}
inline void ledcWrite(int, unsigned) {}
inline void ledcWriteTone(int, unsigned) {}
inline uint32_t pulseIn(int, int, unsigned long) { return 0; }
#include <freertos/task.h>
