#pragma once
#include <Adafruit_GFX.h>

constexpr int ST77XX_BLACK = 0;
constexpr int ST77XX_WHITE = 1;
constexpr int ST77XX_BLUE = 2;
constexpr int ST77XX_RED = 3;
constexpr int ST77XX_GREEN = 4;
constexpr int ST77XX_YELLOW = 5;
constexpr uint8_t ST77XX_MADCTL = 0x36;
constexpr uint8_t ST77XX_MADCTL_MY = 0x80;
constexpr uint8_t ST77XX_MADCTL_RGB = 0;
constexpr int INITR_MINI160x80 = 1;
constexpr int INITR_MINI160x80_PLUGIN = 2;

struct SPIClass;
struct Adafruit_ST7735 {
    Adafruit_ST7735(SPIClass *, int, int, int) {}
};
constexpr int HSPI = 2;
struct SPIClass {
    explicit SPIClass(int) {}
    void begin(int, int, int, int) { assert(!leased); }
    void setFrequency(int) { assert(!leased); }
};
inline void ledcAttach(int, int, int) { assert(!leased); }
inline int backlight;
inline void ledcWrite(int, int level) { assert(!leased); backlight = level; }
