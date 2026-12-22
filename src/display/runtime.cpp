#include <Arduino.h>
#include "main.h"
#include "board/power_state.h"
#include "app/power_activity.h"
#include "driver.h"
#include "panel_state.h"
#include "queue_internal.h"
#include "ui.h"
#include <algorithm>
#include <iterator>

#if defined OLED || defined ST7735_160x80
using namespace fw::display;

namespace {
Panel panel; // Only for loopTask, and for setup() before it.

// A display disabled or unavailable at boot has no usable framebuffer.
bool panelUsable()
{
#ifdef OLED
    if (!oledInitialized())
        return false;
#endif
    return config.oled_enable;
}
} // namespace

void startDisplay() { panel.start(millis()); }
void selectDisplayPage() { panel.select(millis()); }
void displayContentLost() { panel.contentLost(); }

bool pressDisplayButton()
{
    // Without a panel the button still counts through the pages, for the long press.
    return panel.button(millis()) || (!panelUsable() && !fw::power::isPowerSaving());
}
#else
void selectDisplayPage() {}
bool pressDisplayButton() { return true; }
#endif

void msgBox(String msg)
{
#ifdef OLED
    if (!oledInitialized())
        return;
    int x = msg.length() * 6;
    int x1 = (SCREEN_WIDTH / 2) - (x / 2);
    int y1 = (SCREEN_HEIGHT / 2);

    display.fillRect(x1 - 7, y1 - 6, x + 14, 28, BLACK);
    display.drawRect(x1 - 5, y1 - 4, x + 10, 24, WHITE);
    display.drawLine(x1 - 3, y1 + 21, x1 + (x + 10) - 4, y1 + 21, WHITE);
    display.drawLine(x1 + (x + 10) - 4, y1 - 2, x1 + (x + 10) - 4, y1 + 21, WHITE);
    display.setCursor(x1, y1 + 5);
    display.print(msg);
    if (flushDisplay())
        panel.covered(millis());
#endif
}

#if defined OLED || defined ST7735_160x80
static bool drawPage()
{
    static bool (*const pages[])() = {gpsDisp, statisticsDisp, pkgLastDisp, pkgCountDisp, systemDisp, radioDisp, wifiDisp, sensorDisp};
    const bool shown = pages[curTab < std::size(pages) ? curTab : 0]();
#ifndef OLED
    ledcWrite(ST7735_LED_K_Pin, config.disp_brightness);
#endif
    return shown;
}

// The panel is off, unless it has a warning to show.
static bool drawDark()
{
#ifdef OLED
    display.clearDisplay();
    return flushDisplay() && (displayWarns() || switchOledOff());
#else
    display.fillScreen(BLACK);
    flushDisplay();
    ledcWrite(ST7735_LED_K_Pin, displayWarns() ? 5 : 0);
    return true;
#endif
}

static Drawn drawnAs(PopupResult result)
{
    return result == PopupResult::Rendered ? Drawn::Done : result == PopupResult::Skipped ? Drawn::Skipped : Drawn::Refused;
}

void serviceDisplay()
{
    static bool warned = false;
    if (warned != displayWarns())
    {
        warned = !warned;
        panel.contentLost(); // The mark comes or goes, also on a dark panel.
    }

    const bool resting = !panelUsable() || fw::power::isPowerSaving();
    // A popup must be long enough to be seen.
    const PanelTimes times{std::max<uint32_t>(config.dispDelay, 1) * 1000u, config.oled_timeout * 1000u, curTab ? 10000u : 1000u};

    // The heads stay in their queues until they are drawn or need no popup.
    DisplayPacket heard;
    txDisp sent;
    uint32_t sentTicket = 0;
    PopupKind waiting = PopupKind::None;
    if (!resting && peekDisplayPacket(heard))
        waiting = heard.toUs ? PopupKind::Message : PopupKind::Heard;
    else if (!resting && (sentTicket = peekTxDisplayPacket(sent)))
        waiting = PopupKind::Sent;

    const Draw due = panel.next(waiting, times, resting, millis());
    Drawn result = Drawn::Done;
    switch (due)
    {
    case Draw::Nothing:
        return;
    case Draw::Page:
        result = drawPage() ? Drawn::Done : Drawn::Refused;
        break;
    case Draw::Black:
        result = drawDark() ? Drawn::Done : Drawn::Refused;
        break;
    case Draw::Popup:
        result = drawnAs(waiting == PopupKind::Sent ? dispTxWindow(sent) : dispWindow(heard.text));
        if (result == Drawn::Refused)
            break;
        if (waiting == PopupKind::Sent)
            removeTxDisplayPacket(sentTicket);
        else
            receiveDisplayPacket(heard);
        break;
    }
    panel.drawn(due, result, waiting, millis());
}
#endif
