#include <Arduino.h>
#include "main.h"
#include "board/i2c.h"
#include "board/power_state.h"
#include "app/power_activity.h"
#include "config_persistence.h"
#include "driver.h"
#include "queue_internal.h"
#include "ui.h"

void msgBox(String msg)
{
#ifdef OLED
    int x = msg.length() * 6;
    int x1 = (SCREEN_WIDTH / 2) - (x / 2);
    int y1 = (SCREEN_HEIGHT / 2);

    display.fillRect(x1 - 7, y1 - 6, x + 14, 28, BLACK);
    display.drawRect(x1 - 5, y1 - 4, x + 10, 24, WHITE);
    display.drawLine(x1 - 3, y1 + 21, x1 + (x + 10) - 4, y1 + 21, WHITE);
    display.drawLine(x1 + (x + 10) - 4, y1 - 2, x1 + (x + 10) - 4, y1 + 21, WHITE);
    display.setCursor(x1, y1 + 5);
    display.print(msg);
    display.display();
#endif
}

#if defined OLED || defined ST7735_160x80
void serviceDisplay()
{
    // Popup Display
    if ((config.oled_enable == true) && !fw::power::isPowerSaving())
    {
        if (hasRxDisplayPacket())
        {
            if (millis() > timeHalfSec)
            {
                if (xSemaphoreTake(i2c0_mutex, pdMS_TO_TICKS(200)) == pdTRUE)
                {
                    DisplayPacket packet;
                    if (receiveDisplayPacket(packet))
                        dispWindow(String(packet.text), 0, false);
                    xSemaphoreGive(i2c0_mutex);
                }
                timeHalfSec = millis() + (config.dispDelay * 1000);
                oledSleepTimeout = millis() + (config.oled_timeout * 1000);
            }
        }
        else
        {
            // if (!getTransmit())
            // {
            if (hasTxDisplayPacket())
            { // have tx info display
                txDisp txs;
                if (receiveTxDisplayPacket(txs))
                {
                    dispTxWindow(txs);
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
                            showDisp = false;
                            timeHalfSec = 0;
                            oledSleepTimeout = 0;
                            if (xSemaphoreTake(i2c0_mutex, pdMS_TO_TICKS(200)) == pdTRUE)
                            {
#ifdef OLED
                                display.clearDisplay();
                                display.display();
#elif defined(ST7735_160x80)
                                ledcWrite(ST7735_LED_K_Pin, 5);
#endif
                                xSemaphoreGive(i2c0_mutex);
                            }
                        }
                    }
                    else
                    {
                        showDisp = false;
                    }
                }
            }
        }

        if (showDisp)
        {
            showDisp = false;
            timeHalfSec = millis();
            // oledSleepTimeout = millis() + (config.oled_timeout * 1000);
            switch (curTab)
            {
            case 1:
                statisticsDisp();
                timeSec = millis() + 10000;
                break;
            case 2:
                pkgLastDisp();
                timeSec = millis() + 10000;
                break;
            case 3:
                pkgCountDisp();
                timeSec = millis() + 10000;
                break;
            case 4:
                systemDisp();
                timeSec = millis() + 10000;
                break;
            case 5:
                radioDisp();
                timeSec = millis() + 10000;
                break;
            case 6:
                wifiDisp();
                timeSec = millis() + 10000;
                break;
            case 7:
                sensorDisp();
                timeSec = millis() + 10000;
                break;
            case 0:
                gpsDisp();
                timeSec = millis() + 1000;
            }
        }
    }
}
#endif
