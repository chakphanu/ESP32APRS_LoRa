// Enough of Arduino to build lib/RadioLib and the driver on the host. The SPI
// bus leads to a simulated chip.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using boolean = bool;
constexpr int INPUT = 1, OUTPUT = 3, LOW = 0, HIGH = 1, RISING = 1, FALLING = 2;
constexpr int DEC = 10, HEX = 16, OCT = 8, BIN = 2;
constexpr int MSBFIRST = 1, SPI_MODE0 = 0;
#define PROGMEM
#define PGM_P const char *
#define pgm_read_byte(address) (*(address))
#define pgm_read_dword(address) (*(address))
#define ESP_IDF_VERSION_VAL(major, minor, patch) ((major) << 16 | (minor) << 8 | (patch))
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(5, 5, 0)

struct __FlashStringHelper;
struct Printable;
struct String : std::string
{
    using std::string::string;
};
struct SPISettings
{
    SPISettings() = default;
    SPISettings(int, int, int) {}
};
struct SPIClass
{
    void begin() {}
    void end() {}
    void beginTransaction(SPISettings) {}
    void endTransaction() {}
    uint8_t transfer(uint8_t value);
};
extern SPIClass SPI;

void digitalWrite(int pin, int level);
inline void pinMode(int, int) {}
inline int digitalRead(int) { return 0; } // never busy
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void attachInterrupt(int, void (*)(), int) {}
inline void detachInterrupt(int) {}
inline void ledcDetach(int) {}
inline void ledcWrite(int, unsigned) {}
inline void ledcWriteTone(int, unsigned) {}
inline uint32_t pulseIn(int, int, unsigned long) { return 0; }
inline void yield() {}
extern unsigned long clockUs;
inline void delay(unsigned long ms) { clockUs += ms * 1000; }
inline void delayMicroseconds(unsigned long us) { clockUs += us; }
inline unsigned long micros() { return ++clockUs; }
inline unsigned long millis() { return ++clockUs / 1000; }
#define log_d(...)
#define log_e(...)
