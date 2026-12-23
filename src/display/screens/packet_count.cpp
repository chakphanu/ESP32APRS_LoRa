#include "display/present.h"

#if FW_HAS_DISPLAY
#include <Arduino.h>
#include "aprs/history.h"
#include "parse_aprs.h"
#include "../driver.h"
#include "../fonts.h"
#include "../ui.h"

template <class Display> static void drawSmall(Display &display)
{
    uint k = 0;
    int i;
    int y;

    display.clearDisplay();
    display.fillRect(0, 0, 72, 9, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(15, 1);
    display.print("TOP PKG");
    display.setTextColor(WHITE);
    StationRow rows[6];
    const int count = snapshotStations(rows, true);
    k = 0;
    for (i = 0; i < count; i++)
    {
        if (rows[i].time > 0)
        {
            y = 12 + (k * 9);
            display.setCursor(0, y);
            display.setTextColor(WHITE);
            display.setCursor(0, y);
            display.printf("%d:%s", i + 1, rows[i].calsign);
            k++;
            if (k >= 3)
                break;
        }
    }
}
template <class Display> static void drawOled(Display &display)
{
    uint k = 0;
    int i;
    int x;
    int y;
    String str;

    display.fillRect(0, 0, 128, 15, WHITE);
    display.drawRect(0, 16, 128, 48, WHITE);
    display.fillRect(1, 17, 126, 46, BLACK);

    display.setCursor(20, 7);
    display.setTextSize(1);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(BLACK);
    display.print("TOP PKG");
    display.setFont();
    display.setCursor(119, 7);
    display.print("3");
    display.setTextColor(WHITE);

    // display.setCursor(3, 18);

    // display.fillRect(0, 16, 128, 10, WHITE);
    // display.drawLine(0, 16, 0, 63, WHITE);
    // display.drawLine(127, 16, 127, 63, WHITE);
    // display.drawLine(0, 63, 127, 63, WHITE);
    // display.fillRect(1, 25, 126, 38, BLACK);
    // display.setTextColor(BLACK);
    // display.setCursor(30, 17);
    // display.print("TOP PACKAGE");
    // display.setCursor(108, 17);
    // display.print("3/5");
    // display.setTextColor(WHITE);

    StationRow rows[6];
    const int count = snapshotStations(rows, true);
    k = 0;
    for (i = 0; i < count; i++)
    {
        if (rows[i].time > 0)
        {
            y = 18 + (k * 9);
            display.fillRoundRect(2, y, 7, 8, 2, WHITE);
            display.setCursor(3, y);
            display.setTextColor(BLACK);
            switch (rows[i].type)
            {
            case PKG_OBJECT:
                display.print("O");
                break;
            case PKG_ITEM:
                display.print("I");
                break;
            case PKG_MESSAGE:
                display.print("M");
                break;
            case PKG_WX:
                display.print("W");
                break;
            case PKG_TELEMETRY:
                display.print("T");
                break;
            case PKG_QUERY:
                display.print("Q");
                break;
            case PKG_STATUS:
                display.print("S");
                break;
            default:
                display.print("*");
                break;
            }
            display.setTextColor(WHITE);
            display.setCursor(10, y);
            display.print(rows[i].calsign);
            str = String(rows[i].pkg, DEC);
            x = str.length() * 6;
            display.setCursor(126 - x, y);
            display.print(str);
            k++;
            if (k >= 5)
                break;
        }
    }
}
template <class Display> static void drawColour(Display &display)
{
    uint k = 0;
    int i;
    int x;
    int y;
    String str;

    display.fillRect(0, 0, 160, 15, WHITE);
    // display.drawRect(0, 16, 160, 64, WHITE);
    display.fillRect(0, 15, 160, 64, BLACK);

    display.setCursor(35, 7);
    display.setTextSize(1);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(BLACK);
    display.print("TOP PKG");
    display.setFont();
    display.setCursor(150, 7);
    display.print("3");
    display.setTextColor(WHITE);

    StationRow rows[6];
    const int count = snapshotStations(rows, true);
    k = 0;
    for (i = 0; i < count; i++)
    {
        if (rows[i].time > 0)
        {
            y = 18 + (k * 10);
            display.fillRoundRect(2, y, 7, 8, 2, WHITE);
            display.setCursor(3, y);
            display.setTextColor(BLACK);
            switch (rows[i].type)
            {
            case PKG_OBJECT:
                display.print("O");
                break;
            case PKG_ITEM:
                display.print("I");
                break;
            case PKG_MESSAGE:
                display.print("M");
                break;
            case PKG_WX:
                display.print("W");
                break;
            case PKG_TELEMETRY:
                display.print("T");
                break;
            case PKG_QUERY:
                display.print("Q");
                break;
            case PKG_STATUS:
                display.print("S");
                break;
            default:
                display.print("*");
                break;
            }
            display.setTextColor(WHITE);
            display.setCursor(10, y);
            display.print(rows[i].calsign);
            str = String(rows[i].pkg, DEC);
            x = str.length() * 6;
            display.setCursor(158 - x, y);
            display.print(str);
            k++;
            if (k >= 6)
                break;
        }
    }
}
// Each kind of panel has a drawing of its own; only that of this build is made.
template <class Display> static void drawPanel(Display &display)
{
    using fw::display::PanelKind;
    if constexpr (fw::display::panelKind == PanelKind::SmallOled)
        drawSmall(display);
    else if constexpr (fw::display::panelKind == PanelKind::Oled)
        drawOled(display);
    else
        drawColour(display);
}

bool pkgCountDisp()
{
    drawPanel(display);
    return flushDisplay();
}

#endif
