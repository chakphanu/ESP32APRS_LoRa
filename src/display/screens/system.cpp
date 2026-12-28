#include "display/present.h"

#include <Arduino.h>
#include "board/pmu_bus.h"
#include "board/profile.h"
#include <LITTLEFS.h>
#include <esp_timer.h>
#include "storage/flash_gate.h"
#include "../driver.h"
#include "../fonts.h"
#include "../ui.h"

// Since the start, so it needs no clock that is right.
static String upTime()
{
    const uint32_t seconds = esp_timer_get_time() / 1000000;
    char text[24];
    snprintf(text, sizeof(text), "%uD %u:%u:%u", unsigned(seconds / 86400), unsigned(seconds / 3600 % 24), unsigned(seconds / 60 % 60), unsigned(seconds % 60));
    return text;
}

// No numbers while a format holds the file system.
[[maybe_unused]] static String fileRoom()
{
    const fw::storage::FlashUse flash;
    if (!flash)
        return "--";
    return String((float)LITTLEFS.usedBytes() / 1024, 1) + "/" + String((float)LITTLEFS.totalBytes() / 1024, 1) + "KB";
}

// The two panels that show it have always divided by different numbers.
// Nothing on a board without that PMU.
[[maybe_unused]] static void drawPmuBattery(int y, int millivoltsPerVolt)
{
    if constexpr (fw::board::pmuMeasuresBattery)
    {
        display.setCursor(3, y);
        display.print("BAT:");
        uint16_t millivolts;
        int percent;
        String str;
        if (fw::board::readPmuBattery(&millivolts, &percent))
            str = String((float)millivolts / millivoltsPerVolt, 2) + "V" + "(" + String(percent) + "%)";
        else
            str = "--";
        const int x = str.length() * 6;
        display.setCursor(126 - x, y);
        display.print(str);
    }
}

template <class Display> static void drawSmall(Display &display)
{
    int x;
    String str;

    display.clearDisplay();
    display.fillRect(0, 0, 72, 9, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(18, 1);
    display.print("SYSTEM");
    display.setTextColor(WHITE);
    display.setCursor(0, 12);
    display.print("UP:");
    str = upTime();
    x = str.length() * 6;
    display.setCursor(71 - x, 12);
    display.print(str);

    display.setCursor(0, 22);
    display.print("FW:");
    str = "V" + String(VERSION) + String(VERSION_BUILD);
    x = str.length() * 6;
    display.setCursor(71 - x, 22);
    display.print(str);

    display.setCursor(0, 32);
    display.print("RAM:");
    // str = String((float)ESP.getFreeHeap() / 1024, 1) + "/" + String((float)ESP.getHeapSize() / 1024, 1) + "KB";
    str = String((float)ESP.getFreeHeap() / 1024, 1) + "KB";
    x = str.length() * 6;
    display.setCursor(71 - x, 32);
    display.print(str);
}
template <class Display> static void drawOled(Display &display)
{
    int x;
    String str;

    display.fillRect(0, 0, 128, 15, WHITE);
    display.drawRect(0, 16, 128, 48, WHITE);
    display.fillRect(1, 17, 126, 46, BLACK);

    display.setCursor(20, 7);
    display.setTextSize(1);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(BLACK);
    display.print("SYSTEM");
    display.setFont();
    display.setCursor(119, 7);
    display.print("4");
    display.setTextColor(WHITE);

    // display.setCursor(3, 18);
    // // display.print("HMEM:");
    // display.print("MAC");
    // // str = String(ESP.getFreeHeap(), DEC)+"Byte";
    // str = String(WiFi.macAddress());
    // x = str.length() * 6;
    // display.setCursor(126 - x, 18);
    // display.print(str);

    // display.setCursor(3, 26);
    // display.print("IP:");
    // str = String(WiFi.localIP().toString());
    // x = str.length() * 6;
    // display.setCursor(126 - x, 26);
    // display.print(str);

    display.setCursor(3, 18);
    display.print("UPTIME:");
    str = upTime();
    x = str.length() * 6;
    display.setCursor(126 - x, 18);
    display.print(str);

    display.setCursor(3, 26);
    display.print("Firmware:");
    str = "V" + String(VERSION) + String(VERSION_BUILD);
    x = str.length() * 6;
    display.setCursor(126 - x, 26);
    display.print(str);

    display.setCursor(3, 35);
    display.print("RAM:");
    str = String((float)ESP.getFreeHeap() / 1024, 1) + "/" + String((float)ESP.getHeapSize() / 1024, 1) + "KB";
    x = str.length() * 6;
    display.setCursor(126 - x, 35);
    display.print(str);

    // display.setCursor(3, 44);
    // display.print("PSRAM:");
    // str = String((float)ESP.getFreePsram() / 1000, 1) + "/" + String((float)ESP.getPsramSize() / 1000, 1) +"KB";
    // x = str.length() * 6;
    // display.setCursor(126 - x, 44);
    // display.print(str);
    display.setCursor(3, 44);
    display.print("FILE:");
    str = fileRoom();
    x = str.length() * 6;
    display.setCursor(126 - x, 44);
    display.print(str);
    drawPmuBattery(53, 1000);
}
template <class Display> static void drawColour(Display &display)
{
    int x;
    String str;

    display.fillRect(0, 0, 160, 15, WHITE);
    // display.drawRect(0, 16, 160, 64, WHITE);
    display.fillRect(0, 15, 160, 64, BLACK);

    display.setCursor(35, 7);
    display.setTextSize(1);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(BLACK);
    display.print("SYSTEM");
    display.setFont();
    display.setCursor(150, 7);
    display.print("4");
    display.setTextColor(WHITE);

    display.setCursor(3, 18);
    display.print("UPTIME:");
    str = upTime();
    x = str.length() * 6;
    display.setCursor(158 - x, 18);
    display.print(str);

    display.setCursor(3, 28);
    display.print("Firmware:");
    str = "V" + String(VERSION) + String(VERSION_BUILD);
    x = str.length() * 6;
    display.setCursor(158 - x, 28);
    display.print(str);

    display.setCursor(3, 38);
    display.print("RAM:");
    str = String((float)ESP.getFreeHeap() / 1024, 1) + "/" + String((float)ESP.getHeapSize() / 1024, 1) + "KB";
    x = str.length() * 6;
    display.setCursor(158 - x, 38);
    display.print(str);

    display.setCursor(3, 48);
    display.print("PSRAM:");
    str = String((float)ESP.getFreePsram() / 1024, 1) + "/" + String((float)ESP.getPsramSize() / 1024, 1) + "KB";
    x = str.length() * 6;
    display.setCursor(158 - x, 48);
    display.print(str);

    display.setCursor(3, 58);
    display.print("FILE:");
    str = fileRoom();
    x = str.length() * 6;
    display.setCursor(158 - x, 58);
    display.print(str);
    drawPmuBattery(68, 1024);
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

bool systemDisp()
{
    drawPanel(display);
    return flushDisplay();
}
