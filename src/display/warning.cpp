#include "display/present.h"

#if FW_HAS_DISPLAY
#include "warning.h"

#include <Arduino.h>
#include "config.h"
#include "driver.h"

namespace {
#ifdef OLED
constexpr uint16_t ink = WHITE, ground = BLACK;
bool canDraw() { return oledInitialized(); }
#else
constexpr uint16_t ink = ST77XX_WHITE, ground = ST77XX_RED;
bool canDraw() { return true; }
#endif

// Above the number of the page, so that it hides nothing there. As a picture it
// leaves the font, the colour and the cursor of a screen alone.
#ifdef SSD1306_72x40
constexpr int markWidth = 3; // "!"
const uint8_t mark[] = {0x40, 0x40, 0x40, 0x40, 0x40, 0x00, 0x40};
const char *const lines[] = {"! WARNING !", "ANY STATION", "CAN COMMAND", "THIS DEVICE"};
#else
constexpr int markWidth = 15; // "AT!"
const uint8_t mark[] = {0x39, 0xF4, 0x44, 0x44, 0x44, 0x44, 0x7C, 0x44, 0x44, 0x44, 0x44, 0x40, 0x44, 0x44};
const char *const lines[] = {"WARNING", "Any station can", "change and restart", "this device by radio.", "Web page to stop it:", "Signed commands"};
#endif
} // namespace

bool displayWarns() { return config.message_commands == fw::CommandMode::Insecure; }

void drawWarningMark()
{
    if (displayWarns())
        display.drawBitmap(SCREEN_WIDTH - markWidth, 0, mark, markWidth, 7, ink, ground);
}

void showStartWarning()
{
    if (!displayWarns())
        return;
    if (!canDraw())
        return;
    display.fillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BLACK);
    display.setFont();
    display.setTextSize(1);
    display.setTextColor(WHITE);
    int y = 0;
    for (const char *const line : lines)
    {
        display.setCursor(0, y);
        display.print(line);
        y += 10;
    }
    if (flushDisplay())
        delay(5000);
}
#endif
