#pragma once
#include "board/profile.h"
#include "warning.h"

#ifdef OLED
#include <Adafruit_GFX.h>
#include <Adafruit_I2CDevice.h>

#if defined(SSD1306_72x40)
#define SCREEN_WIDTH 72  // OLED display width, in pixels
#define SCREEN_HEIGHT 40 // OLED display height, in pixels
#else
#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 64 // OLED display height, in pixels
#endif

// Declaration for an SSD1306 display connected to I2C (SDA, SCL pins)
#ifdef SH1106
#include <Adafruit_SH1106.h>
#define SCREEN_ADDRESS 0x3C ///< See datasheet for Address; 0x3D for 128x64, 0x3C for 128x32
extern Adafruit_SH1106 display;
#else
#include <Adafruit_SSD1306.h>
#ifdef SSD1306_72x40
#define SSD1306_NO_SPLASH
#define SCREEN_ADDRESS 0x3C
#else
#define SCREEN_ADDRESS 0x3C //(0x3C for 32-pixel-tall displays, 0x3D for all others).
#endif
extern Adafruit_SSD1306 display;

#endif

// Owned by setup and the display loop; the buffer must exist before drawing.
bool initializeOled(uint8_t rotation);
bool oledInitialized();
// A true result means the vendor call ran under an accepted lease. These
// void vendor transfers do not report whether the panel acknowledged it.
// Everything that is shown goes through here, with the mark of warning.h on top.
bool flushDisplay();
// Until the next flushDisplay().
bool switchOledOff();
bool sendOledCommand(uint8_t command);

#endif

#if defined(ST7735_160x80) || defined(NV3022B3)
#include <Adafruit_GFX_Buffer.h>
#include <Adafruit_GFX.h>    // Core graphics library
#include <Adafruit_ST7735.h> // Hardware-specific library for ST7735
#include "Adafruit_miniTFTWing.h"

#define SCREEN_WIDTH 160
#define SCREEN_HEIGHT 80

#define BLACK ST77XX_BLACK
#define WHITE ST77XX_WHITE

#define ST7735_WIDTH SCREEN_WIDTH
#define ST7735_HEIGHT SCREEN_HEIGHT
#ifdef NV3022B3
#define ST7735_MODEL INITR_MINI160x80
#else
// mini 160x80, rotate left (INITR_MINI160x80_PLUGIN)
#define ST7735_MODEL INITR_MINI160x80_PLUGIN
#endif

typedef Adafruit_ST7735 display_t;
typedef Adafruit_GFX_Buffer<display_t> GFXBuffer_t;
extern GFXBuffer_t display;
extern SPIClass TFT_SPI;

// The registers of the panel, after every loss of its power. Takes about a second.
void setUpTft();
// The light behind the panel as in the settings. Only runtime.cpp writes it.
void lightDisplay();

inline bool flushDisplay()
{
    drawWarningMark();
    display.display();
    return true;
}

#endif
