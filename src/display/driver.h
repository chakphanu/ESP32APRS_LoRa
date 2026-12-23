#pragma once
#include "board/profile.h"
#include "display/present.h"
#include "warning.h"

#include <stdint.h>

// The panel of the build: its driver object, its geometry and what differs between the
// kinds of panels. oled.cpp and st7735.cpp have the object. What only one kind has is
// declared for all of them, so that code calls it under if constexpr.
bool initializeOled(uint8_t rotation);
bool oledInitialized();
// A true result means the vendor call ran under an accepted lease. These
// void vendor transfers do not report whether the panel acknowledged it.
// Everything that is shown goes through flushDisplay(), with the mark of warning.h on top.
bool flushDisplay();
// Until the next flushDisplay().
bool switchOledOff();
bool sendOledCommand(uint8_t command);
// The registers of the colour panel, after every loss of its power. Takes about a second.
void setUpTft();
// The bus and the light of the colour panel, once at the start.
void startTft();
// The light behind the colour panel as in the settings. Only runtime.cpp writes it.
void lightDisplay();
// The PWM of that light, for runtime.cpp alone.
void setPanelLight(uint8_t value);

#ifdef OLED
#include <Adafruit_GFX.h>
#include <Adafruit_I2CDevice.h>

inline constexpr int SCREEN_WIDTH = fw::display::panelKind == fw::display::PanelKind::SmallOled ? 72 : 128;
inline constexpr int SCREEN_HEIGHT = fw::display::panelKind == fw::display::PanelKind::SmallOled ? 40 : 64;
// On I2C. 0x3D is the other address that such panels have.
inline constexpr uint8_t SCREEN_ADDRESS = 0x3C;

#ifdef SH1106
#include <Adafruit_SH1106.h>
extern Adafruit_SH1106 display;
#else
#include <Adafruit_SSD1306.h>
extern Adafruit_SSD1306 display;
#endif

// A screen has a drawing for the colour panel too. It is read here, but not made, so it
// needs the names of its colours.
#define ST77XX_BLACK 0x0000
#define ST77XX_WHITE 0xFFFF
#define ST77XX_RED 0xF800
#define ST77XX_GREEN 0x07E0
#define ST77XX_BLUE 0x001F
#define ST77XX_CYAN 0x07FF
#define ST77XX_YELLOW 0xFFE0
#define ST77XX_ORANGE 0xFC00

inline void wipePanel() { display.clearDisplay(); }
// False: there is no panel to draw on.
inline bool panelDrawable() { return oledInitialized(); }
// False: the controller did not take the order, and nothing may be drawn now.
inline bool wakePanelController()
{
    if (!sendOledCommand(0xE4))
        return false;
    delay(10);
    return true;
}
inline constexpr uint16_t warningGround = BLACK;

#elif defined(ST7735_160x80)
#include <Adafruit_GFX_Buffer.h>
#include <Adafruit_GFX.h>    // Core graphics library
#include <Adafruit_ST7735.h> // Hardware-specific library for ST7735

inline constexpr int SCREEN_WIDTH = 160;
inline constexpr int SCREEN_HEIGHT = 80;

#define BLACK ST77XX_BLACK
#define WHITE ST77XX_WHITE

// mini 160x80; the other one is rotated left (INITR_MINI160x80_PLUGIN)
#define ST7735_MODEL (fw::display::nv3022b3 ? INITR_MINI160x80 : INITR_MINI160x80_PLUGIN)

typedef Adafruit_ST7735 display_t;
typedef Adafruit_GFX_Buffer<display_t> GFXBuffer_t;
extern GFXBuffer_t display;
extern SPIClass TFT_SPI;

inline void wipePanel() { display.fillScreen(BLACK); }
inline bool panelDrawable() { return true; }
inline bool wakePanelController() { return true; }
inline bool flushDisplay()
{
    drawWarningMark();
    display.display();
    return true;
}
inline constexpr uint16_t warningGround = ST77XX_RED;
#endif
