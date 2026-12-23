#include "display/present.h"

#if FW_HAS_DISPLAY
#include "main.h"
#include "sensors/monitor.h"
#include "../driver.h"
#include "../fonts.h"
#include "../ui.h"

template <class Display> static void drawSmall(Display &display, const fw::sensor::Monitor &monitor)
{
    uint k = 0;
    int i;
    int x;
    int y;
    String str;

    display.clearDisplay();
    display.fillRect(0, 0, 72, 9, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(18, 1);
    display.print("SENSOR");
    display.setTextColor(WHITE);
    for (i = 0; i < SENSOR_NUMBER; i++)
    {
        if (monitor.labels[i].enabled || (!monitor.labelsAvailable && i == 0))
        {
            y = 12 + (k * 9);
            if (++k > 5)
                break;
            display.setTextColor(WHITE);
            display.setCursor(0, y);
            display.printf("%i:", i + 1);
            if (monitor.sampleValid(i))
                str = String(monitor.snapshot.value.sample[i], monitor.labels[i].digits) + String(monitor.labels[i].unit);
            else
                str = "--";
            x = str.length() * 6;
            display.setCursor(71 - x, y);
            display.print(str);
        }
    }
}
template <class Display> static void drawOled(Display &display, const fw::sensor::Monitor &monitor)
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
    display.print("SENSOR");
    display.setFont();
    display.setCursor(119, 7);
    display.print("7");
    display.setTextColor(WHITE);

    for (i = 0; i < SENSOR_NUMBER; i++)
    {
        if (monitor.labels[i].enabled || (!monitor.labelsAvailable && i == 0))
        {
            y = 18 + (k * 9);
            if (++k > 5)
                break;
            display.setTextColor(WHITE);
            display.setCursor(2, y);
            display.print(String(monitor.labels[i].parm).substring(0, 12));
            if (monitor.sampleValid(i))
                str = String(monitor.snapshot.value.sample[i], monitor.labels[i].digits) + String(monitor.labels[i].unit);
            else
                str = "--";
            x = str.length() * 6;
            display.setCursor(126 - x, y);
            display.print(str);
        }
    }
}
template <class Display> static void drawColour(Display &display, const fw::sensor::Monitor &monitor)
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
    display.print("SENSOR");
    display.setFont();
    display.setCursor(150, 7);
    display.print("7");
    display.setTextColor(WHITE);

    for (i = 0; i < SENSOR_NUMBER; i++)
    {
        if (monitor.labels[i].enabled || (!monitor.labelsAvailable && i == 0))
        {
            y = 18 + (k * 9);
            if (++k > 6)
                break;
            display.setTextColor(WHITE);
            display.setCursor(2, y);
            display.print(String(monitor.labels[i].parm).substring(0, 15));
            if (monitor.sampleValid(i))
                str = String(monitor.snapshot.value.sample[i], monitor.labels[i].digits) + String(monitor.labels[i].unit);
            else
                str = "--";
            x = str.length() * 6;
            display.setCursor(158 - x, y);
            display.print(str);
        }
    }
}
// Each kind of panel has a drawing of its own; only that of this build is made.
template <class Display> static void drawPanel(Display &display, const fw::sensor::Monitor &monitor)
{
    using fw::display::PanelKind;
    if constexpr (fw::display::panelKind == PanelKind::SmallOled)
        drawSmall(display, monitor);
    else if constexpr (fw::display::panelKind == PanelKind::Oled)
        drawOled(display, monitor);
    else
        drawColour(display, monitor);
}

bool sensorDisp()
{
    fw::sensor::Monitor monitor;
    fw::sensor::captureMonitor(monitor);

    drawPanel(display, monitor);
    return flushDisplay();
}

#endif
