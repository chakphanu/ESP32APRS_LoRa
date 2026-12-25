#include <Arduino.h>
#include <SPI.h>
#include "main.h"
#include "driver.h"
#include "display/runtime.h"
#include "app/memory_ledger.h"

static_assert(fw::board::profile.panel.cs >= 0 && fw::board::profile.panel.dc >= 0 &&
                  fw::board::profile.panel.sclk >= 0 && fw::board::profile.panel.mosi >= 0,
              "The profile of this board has no pins for a panel on SPI.");

// The buffer keeps the address of the bus, so the bus comes first.
static SPIClass TFT_SPI(HSPI);
GFXBuffer_t display = GFXBuffer_t(SCREEN_HEIGHT, SCREEN_WIDTH,
                                  display_t(&TFT_SPI, fw::board::profile.panel.cs, fw::board::profile.panel.dc, fw::board::profile.panel.reset));

namespace {
void setColours()
{
    if constexpr (fw::display::nv3022b3)
    {
        uint8_t madctl = 0;
        madctl = ST77XX_MADCTL_MY | ST77XX_MADCTL_RGB;
        display.sendCommand(ST77XX_MADCTL, &madctl, 1);
        display.invertDisplay(true);
    }
    else
        display.invertDisplay(false);
}
} // namespace

void startTft()
{
    constexpr const fw::board::Panel &panel = fw::board::profile.panel;
    // The global object has taken it.
    fw::memory::noteBlock("Display picture", display.getBuffer(), SCREEN_WIDTH * SCREEN_HEIGHT * sizeof(uint16_t));
    TFT_SPI.begin(panel.sclk, -1, panel.mosi, panel.cs);
    TFT_SPI.setFrequency(40000000);
    ledcAttach(panel.light, 10000, 8);
    lightDisplay();
    setUpTft();
}

void setPanelLight(uint8_t value) { ledcWrite(fw::board::profile.panel.light, value); }

void setUpTft()
{
    display.initR(ST7735_MODEL); // initialize a ST7735S chip, mini display
    if (config.disp_flip)
        display.setRotation(3);
    else
        display.setRotation(1);
    setColours();
    display.setAddrWindow(0, 0, 160, 80);
    display.enableDisplay(true);
}
