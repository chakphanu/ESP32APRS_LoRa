#include <Arduino.h>
#include "main.h"
#include "board/power_state.h"
#include "app/power_activity.h"
#include "driver.h"
#include "panel_state.h"
#include "queue_internal.h"
#include "ui.h"
#include "display/present.h"
#include <algorithm>
#include <iterator>

#if FW_HAS_DISPLAY
using namespace fw::display;

namespace {
Panel panel; // Only for loopTask, and for setup() before it.

// Of the colour panel: what it has lost with its power, and its light.
bool started = false, unpowered = false;

// Only when there is something to show, because it takes a second.
void wakeTft()
{
    if constexpr (st7735)
    {
        if (unpowered)
            setUpTft();
        unpowered = false;
    }
}

// Nobody else writes the light, or a dark panel would show its old picture again.
constexpr uint8_t markLight = 5;
bool fullLight = false;
uint8_t light = 0;
void setLight(uint8_t value)
{
    light = value;
    if constexpr (st7735)
        setPanelLight(value);
}

// A display disabled or unavailable at boot has no usable framebuffer.
bool panelReady()
{
    if constexpr (oled)
        return oledInitialized();
    else
        return started;
}

// The panel is off, unless it has a warning to show.
bool drawDark(bool marked)
{
    if constexpr (oled)
    {
        wipePanel();
        return flushDisplay() && (marked || switchOledOff());
    }
    else
    {
        fullLight = false;
        marked = marked && !(unpowered && fw::power::isPowerSaving());
        if (marked)
            wakeTft();
        if (!unpowered)
        {
            wipePanel();
            flushDisplay();
        }
        setLight(marked ? markLight : 0);
        return true;
    }
}

void noteStart()
{
    if constexpr (st7735)
        started = config.oled_enable;
}
void relightIfChanged()
{
    if constexpr (st7735)
        if (fullLight && light != config.disp_brightness)
            lightDisplay(); // The setting has changed.
}
void wakeFor(Draw due)
{
    if constexpr (st7735)
        if (due == Draw::Page || due == Draw::Popup)
            wakeTft();
}
void lightAfter(Draw due, Drawn result)
{
    if constexpr (st7735)
        if (due != Draw::Black && result == Drawn::Done)
            lightDisplay();
}

bool panelUsable() { return panelReady() && config.oled_enable; }

// Only the owner switches the display off, so there it needs no warning.
bool darkIsMarked() { return displayWarns() && config.oled_enable; }
} // namespace

void invalidateTftPower()
{
    if (!started)
        return;
    unpowered = true;
    fullLight = false;
    setLight(0); // Also that of the mark.
}
void lightDisplay()
{
    fullLight = true;
    setLight(config.disp_brightness);
}

void startDisplay()
{
    noteStart();
    panel.start(millis());
}
// Whoever asks for a page wants to see it, and not what waits.
void selectDisplayPage()
{
    dropDisplayPackets();
    panel.select(millis());
}
void displayContentLost() { panel.contentLost(); }

bool pressDisplayButton()
{
    dropDisplayPackets();
    // Without a panel the button still counts through the pages, for the long press.
    return panel.button(millis()) || (!panelUsable() && !fw::power::isPowerSaving());
}

void darkenDisplay(bool forGood)
{
    if (!panelReady())
        return;
    if (forGood)
        panel.contentLost(); // It may be dark with the mark already.
    // There may be no later pass before the sleep.
    for (int tries = 0; tries < 3; ++tries)
    {
        panel.retryBlack();
        if (panel.next(PopupKind::None, {}, true, millis()) != Draw::Black)
            return;
        panel.drawn(Draw::Black, drawDark(darkIsMarked() && !forGood) ? Drawn::Done : Drawn::Refused, PopupKind::None, millis());
    }
}
void msgBox(String msg)
{
    // The colour panel shows no such box.
    if (!oled || !panelUsable() || fw::power::isPowerSaving())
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
}
#else
void selectDisplayPage() {}
bool pressDisplayButton() { return true; }
void darkenDisplay(bool) {}
void msgBox(String) {}
#endif

#if FW_HAS_DISPLAY
static bool drawPage()
{
    static bool (*const pages[])() = {gpsDisp, statisticsDisp, pkgLastDisp, pkgCountDisp, systemDisp, radioDisp, wifiDisp, sensorDisp};
    return pages[curTab < std::size(pages) ? curTab : 0]();
}

static Drawn drawnAs(PopupResult result)
{
    return result == PopupResult::Rendered ? Drawn::Done : result == PopupResult::Skipped ? Drawn::Skipped : Drawn::Refused;
}

void serviceDisplay()
{
    static bool warned = false, enabled = true;
    if (warned != displayWarns() || enabled != config.oled_enable)
    {
        if (!enabled && config.oled_enable)
            panel.start(millis()); // The owner wants to see something.
        warned = displayWarns();
        enabled = config.oled_enable;
        panel.contentLost(); // The mark comes or goes, also on a dark panel.
    }
    if (!panelReady())
        return;
    relightIfChanged();

    const bool resting = !config.oled_enable || fw::power::isPowerSaving();
    // A popup must be long enough to be seen.
    const PanelTimes times{std::max<uint32_t>(config.dispDelay, 1) * 1000u, config.oled_timeout * 1000u, curTab ? 10000u : 1000u};

    // The heads stay in their queues until they are drawn or need no popup.
    DisplayPacket heard;
    txDisp sent;
    uint32_t ticket = 0;
    PopupKind waiting = PopupKind::None;
    if (!resting && (ticket = peekDisplayPacket(heard)))
        waiting = heard.toUs ? PopupKind::Message : PopupKind::Heard;
    else if (!resting && (ticket = peekTxDisplayPacket(sent)))
        waiting = PopupKind::Sent;

    const Draw due = panel.next(waiting, times, resting, millis());
    Drawn result = Drawn::Done;
    wakeFor(due);
    switch (due)
    {
    case Draw::Nothing:
        return;
    case Draw::Page:
        result = drawPage() ? Drawn::Done : Drawn::Refused;
        break;
    case Draw::Black:
        result = drawDark(darkIsMarked()) ? Drawn::Done : Drawn::Refused;
        break;
    case Draw::Popup:
        result = drawnAs(waiting == PopupKind::Sent ? dispTxWindow(sent) : dispWindow(heard.text));
        if (result == Drawn::Refused)
            break;
        if (waiting == PopupKind::Sent)
            removeTxDisplayPacket(ticket);
        else
            removeDisplayPacket(ticket);
        break;
    }
    lightAfter(due, result);
    panel.drawn(due, result, waiting, millis());
}
#endif
