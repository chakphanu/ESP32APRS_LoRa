#include <Arduino.h>
#include "main.h"
#include "board/power_state.h"
#include "app/power_activity.h"
#include "config_persistence.h"
#include "driver.h"
#include "queue_internal.h"
#include "ui.h"

#if defined OLED || defined ST7735_160x80
namespace {
bool holdPageUntilPopupDeadline = false;
bool manualPageRequested = false;
}
#endif

void requestDisplayPage()
{
    showDisp = true;
    timeSec = timeHalfSec = millis();
#if defined OLED || defined ST7735_160x80
    manualPageRequested = true;
#endif
}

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
    flushDisplay();
#endif
}

#if defined OLED || defined ST7735_160x80
static void renderPage()
{
    showDisp = false;
    timeHalfSec = millis();
    // oledSleepTimeout = millis() + (config.oled_timeout * 1000);
    switch (curTab)
    {
    case 1:
        showDisp = !statisticsDisp();
        timeSec = millis() + 10000;
        break;
    case 2:
        showDisp = !pkgLastDisp();
        timeSec = millis() + 10000;
        break;
    case 3:
        showDisp = !pkgCountDisp();
        timeSec = millis() + 10000;
        break;
    case 4:
        showDisp = !systemDisp();
        timeSec = millis() + 10000;
        break;
    case 5:
        showDisp = !radioDisp();
        timeSec = millis() + 10000;
        break;
    case 6:
        showDisp = !wifiDisp();
        timeSec = millis() + 10000;
        break;
    case 7:
        showDisp = !sensorDisp();
        timeSec = millis() + 10000;
        break;
    case 0:
        showDisp = !gpsDisp();
        timeSec = millis() + 1000;
    }
}

void serviceDisplay()
{
#ifdef OLED
    // A display disabled or unavailable at boot has no usable framebuffer.
    if (!oledInitialized())
        return;
#endif
    // Popup Display
    if ((config.oled_enable == true) && !fw::power::isPowerSaving())
    {
        if (manualPageRequested)
        {
            // A button or encoder action explicitly interrupts a popup.
            holdPageUntilPopupDeadline = false;
            renderPage();
            manualPageRequested = showDisp;
            return;
        }
        if (millis() >= timeHalfSec)
            holdPageUntilPopupDeadline = false;

        if (hasRxDisplayPacket())
        {
            if (millis() > timeHalfSec)
            {
                DisplayPacket packet;
                PopupResult result = PopupResult::Skipped;
                if (peekDisplayPacket(packet))
                {
                    result = dispWindow(packet.text);
                    if (result != PopupResult::Deferred)
                        receiveDisplayPacket(packet);
                }
                // Preserve a rendered popup's lifetime and a refused head's retry
                // deadline. A skipped record needs no time on the panel: it neither
                // delays the next one nor keeps the panel on.
                if (result != PopupResult::Skipped)
                {
                    timeHalfSec = millis() + (config.dispDelay * 1000);
                    oledSleepTimeout = millis() + (config.oled_timeout * 1000);
                    holdPageUntilPopupDeadline = true;
                    return;
                }
            }
        }
        else
        {
            // if (!getTransmit())
            // {
            if (hasTxDisplayPacket())
            { // have tx info display
                txDisp txs;
                if (peekTxDisplayPacket(txs))
                {
                    const PopupResult result = dispTxWindow(txs);
                    if (result == PopupResult::Deferred)
                        return;
                    if (result == PopupResult::Rendered)
                        holdPageUntilPopupDeadline = true;
                    receiveTxDisplayPacket(txs);
                    const unsigned long displayStart = millis();
                    while (millis() - displayStart < 1000)
                    {
                        fw::settings::service();
                        delay(100);
                    }
                    // if (menuSel == 0)
                    //     curTabOld = curTab + 1;
                }
            }
            // }

            // TX's settings service may have occupied the entire popup interval.
            if (millis() >= timeHalfSec)
                holdPageUntilPopupDeadline = false;

            // Sleep display
            if (millis() > timeHalfSec)
            {
                if (millis() > timeSec && timeHalfSec > 0)
                {
                    timeSec = millis() + 10000;
                    showDisp = true;
                    // if(curTab<4)
                    //  curTab++;
                    //  if (curTab > 4)
                    //      curTab = 0;
                    //  timeHalfSec = 0;
                    //  oledSleepTimeout = millis() + (config.oled_timeout * 1000);
                }
                else
                {
                    if (config.oled_enable)
                    {
                        if (millis() > oledSleepTimeout && oledSleepTimeout > 0)
                        {
#ifdef OLED
                            display.clearDisplay();
                            if (!flushDisplay())
                                return;
#elif defined(ST7735_160x80)
                            ledcWrite(ST7735_LED_K_Pin, 5);
#endif
                            showDisp = false;
                            timeHalfSec = 0;
                            oledSleepTimeout = 0;
                        }
                    }
                    else
                    {
                        showDisp = false;
                    }
                }
            }
        }

        if (showDisp && !holdPageUntilPopupDeadline)
            renderPage();
    }
}
#endif
