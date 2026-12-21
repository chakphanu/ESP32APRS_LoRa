#if defined OLED || defined ST7735_160x80
#include "main.h"
#include "sensor.h"
#include "../driver.h"
#include "../fonts.h"
#include "../ui.h"

bool sensorDisp()
{

    // uint8 wifi = 0, k = 0, l;
    uint k = 0;
    int i;
    // char list[4];
    int x, y;
    String str;
    // String times;
    // pkgListType *ptr[100];
#ifdef OLED
#ifdef SSD1306_72x40
    display.clearDisplay();
    display.fillRect(0, 0, 72, 9, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(18, 1);
    display.print("SENSOR");
    display.setTextColor(WHITE);
    for (i = 0; i < 10; i++)
    {
        if (config.sensor[i].enable)
        {
            y = 12 + (k * 9);
            if (++k > 5)
                break;
            display.setTextColor(WHITE);
            display.setCursor(0, y);
            display.printf("%i:", i + 1);
            // display.print(String(config.sensor[i].parm).substring(0, 12));
            str = String(sen[i].sample, 2) + String(config.sensor[i].unit);
            x = str.length() * 6;
            display.setCursor(71 - x, y);
            display.print(str);
        }
    }
#else
    display.fillRect(0, 0, 128, 15, WHITE);
    display.drawRect(0, 16, 128, 48, WHITE);
    display.fillRect(1, 17, 126, 46, BLACK);

    display.setCursor(20, 7);
    display.setTextSize(1);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(BLACK);
    display.print("SENSOR");
    display.setFont();
    display.setCursor(119, 7);
    display.print("7");
    display.setTextColor(WHITE);

    for (i = 0; i < 10; i++)
    {
        if (config.sensor[i].enable)
        {
            y = 18 + (k * 9);
            if (++k > 5)
                break;
            display.setTextColor(WHITE);
            display.setCursor(2, y);
            display.print(String(config.sensor[i].parm).substring(0, 12));
            str = String(sen[i].sample, 2) + String(config.sensor[i].unit);
            x = str.length() * 6;
            display.setCursor(126 - x, y);
            display.print(str);
        }
    }
#endif
    return flushDisplay();
#elif defined(ST7735_160x80)
    display.fillRect(0, 0, 160, 15, WHITE);
    // display.drawRect(0, 16, 160, 64, WHITE);
    display.fillRect(0, 15, 160, 64, BLACK);

    display.setCursor(35, 7);
    display.setTextSize(1);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(BLACK);
    display.print("SENSOR");
    display.setFont();
    display.setCursor(150, 7);
    display.print("7");
    display.setTextColor(WHITE);

    for (i = 0; i < 10; i++)
    {
        if (config.sensor[i].enable)
        {
            y = 18 + (k * 9);
            if (++k > 6)
                break;
            display.setTextColor(WHITE);
            display.setCursor(2, y);
            display.print(String(config.sensor[i].parm).substring(0, 15));
            str = String(sen[i].sample, 2) + String(config.sensor[i].unit);
            x = str.length() * 6;
            display.setCursor(158 - x, y);
            display.print(str);
        }
    }
    return flushDisplay();
#endif
}

#endif
