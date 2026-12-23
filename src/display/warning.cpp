#include "display/present.h"

#if FW_HAS_DISPLAY
#include "warning.h"

#include <Arduino.h>
#include "config.h"
#include "driver.h"

namespace {
constexpr uint16_t ink = WHITE;
bool canDraw() { return !fw::display::oled || oledInitialized(); }

// Above the number of the page, so that it hides nothing there. As a picture it
// leaves the font, the colour and the cursor of a screen alone.
constexpr bool smallPanel = fw::display::panelKind == fw::display::PanelKind::SmallOled;
constexpr int markWidth = smallPanel ? 3 : 15; // "!" or "AT!"
const uint8_t smallMark[] = {0x40, 0x40, 0x40, 0x40, 0x40, 0x00, 0x40};
const uint8_t wideMark[] = {0x39, 0xF4, 0x44, 0x44, 0x44, 0x44, 0x7C, 0x44, 0x44, 0x44, 0x44, 0x40, 0x44, 0x44};
const char *const smallLines[] = {"! WARNING !", "ANY STATION", "CAN COMMAND", "THIS DEVICE"};
const char *const wideLines[] = {"WARNING", "Any station can", "change and restart", "this device by radio.", "Web page to stop it:", "Signed commands"};

template <size_t N> void printLines(const char *const (&lines)[N])
{
    int y = 0;
    for (const char *const line : lines)
    {
        display.setCursor(0, y);
        display.print(line);
        y += 10;
    }
}
} // namespace

bool displayWarns() { return config.message_commands == fw::CommandMode::Insecure; }

void drawWarningMark()
{
    if (displayWarns())
        display.drawBitmap(SCREEN_WIDTH - markWidth, 0, smallPanel ? smallMark : wideMark, markWidth, 7, ink, warningGround);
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
    if constexpr (smallPanel)
        printLines(smallLines);
    else
        printLines(wideLines);
    if (flushDisplay())
        delay(5000);
}
#endif
