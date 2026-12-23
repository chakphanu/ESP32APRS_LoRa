#include "display/present.h"

#if FW_HAS_DISPLAY
#include <Arduino.h>
#include "position/gnss.h"
#include "position/ui.h"
#include "aprs/beacon.h"
#include "parse_aprs.h"
#include "../compass.h"
#include "../driver.h"
#include "../fonts.h"
#include "../ui.h"

using fw::position::kUiUnavailable;

// Format one GNSS value, or "--" when this frame's read cannot supply it.
static String uiValue(bool shown, double value, unsigned int decimals, const char *unit = "")
{
    if (!shown)
        return String(kUiUnavailable);
    return String(value, decimals) + unit;
}

static String uiDate(bool shown, const fw::position::PositionData &gnss)
{
    if (!shown)
        return String(kUiUnavailable);
    return String(gnss.day(), DEC) + "/" + String(gnss.month(), DEC) + "/" + String(gnss.year(), DEC);
}

static String uiTime(bool shown, const fw::position::PositionData &gnss)
{
    if (!shown)
        return String(kUiUnavailable);
    return String(gnss.hour(), DEC) + ":" + String(gnss.minute(), DEC) + ":" + String(gnss.second(), DEC) + "z";
}

static void printSatellites(bool shown, const fw::position::PositionData &gnss)
{
    if (shown)
        display.print(gnss.quality.satellites);
    else
        display.print(kUiUnavailable);
}

template <class Display> static void drawSmall(Display &display, const fw::position::PositionData &gnss, const fw::position::UiFields &shown)
{
    String str;

    display.clearDisplay();
    display.fillRect(0, 0, 72, 9, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(24, 1);
    display.print("GNSS");
    display.setTextColor(WHITE);
    str = "LAT " + uiValue(shown.location, gnss.latitude, 4);
    display.setCursor(0, 12);
    display.print(str);
    str = "LON " + uiValue(shown.location, gnss.longitude, 4);
    display.setCursor(0, 22);
    display.print(str);
    str = "Alt " + uiValue(shown.altitude, gnss.altitudeM(), 0, "m");
    display.setCursor(0, 32);
    display.print(str);
}
template <class Display> static void drawOled(Display &display, const fw::position::PositionData &gnss, const fw::position::UiFields &shown)
{
    int x;
    String str;
    if (gps_mode == 0)
    {
        display.fillRect(0, 0, 128, 15, WHITE);
        display.drawRect(0, 16, 128, 48, WHITE);
        display.fillRect(1, 17, 126, 46, BLACK);

        display.setCursor(20, 7);
        display.setTextSize(1);
        display.setFont(&FreeSansBold9pt7b);
        display.setTextColor(BLACK);

        // display.fillRect(0, 16, 128, 10, WHITE);
        // display.drawLine(0, 16, 0, 63, WHITE);
        // display.drawLine(127, 16, 127, 63, WHITE);
        // display.drawLine(0, 63, 127, 63, WHITE);
        // display.fillRect(1, 25, 126, 38, BLACK);
        // display.setTextColor(BLACK);
        // display.setCursor(35, 17);
        display.print("GPS INFO");
        display.setCursor(119, 17);
        display.print("0");
        display.setTextColor(WHITE);
        display.setFont();

        display.setCursor(3, 18);
        display.print("LAT:");
        str = uiValue(shown.location, gnss.latitude, 5);
        x = str.length() * 6;
        display.setCursor(80 - x, 18);
        display.print(str);

        display.setCursor(3, 26);
        display.print("LON:");
        str = uiValue(shown.location, gnss.longitude, 5);
        x = str.length() * 6;
        display.setCursor(80 - x, 26);
        display.print(str);

        display.drawYBitmap(90, 19, &Icon_TableB[50][0], 16, 16, WHITE);
        display.setCursor(110, 25);
        printSatellites(shown.quality, gnss);

        display.setCursor(3, 35);
        display.print("ALT:");
        str = uiValue(shown.altitude, gnss.altitudeM(), 0, "m");
        x = str.length() * 6;
        display.setCursor(80 - x, 35);
        display.print(str);

        display.setCursor(3, 44);
        display.print("SPD:");
        str = uiValue(shown.motion, gnss.speedKmh(), 1, "kph");
        x = str.length() * 6;
        display.setCursor(80 - x, 44);
        display.print(str);

        display.setCursor(90, 44);
        display.print("CST:");
        str = uiValue(shown.motion, gnss.courseDeg, 0);
        x = str.length() * 6;
        display.setCursor(126 - x, 44);
        display.print(str);

        display.setCursor(3, 54);
        // display.print("TIME:");
        str = uiDate(shown.date, gnss);
        display.setCursor(3, 53);
        display.print(str);
        str = uiTime(shown.time, gnss);
        x = str.length() * 6;
        display.setCursor(126 - x, 53);
        display.print(str);
    }
    else
    {
        // display.clearDisplay();
        display.fillRect(0, 0, 128, 64, BLACK);
        display.drawYBitmap(90, 0, &Icon_TableB[50][0], 16, 16, WHITE);
        display.setCursor(107, 7);
        display.setTextSize(1);
        display.setFont(&FreeSansBold9pt7b);
        printSatellites(shown.quality, gnss);

        struct tm tmstruct;
        char strTime[10];
        tmstruct.tm_year = 0;
        getLocalTime(&tmstruct, 100);
        sprintf(strTime, "%02d:%02d:%02d", tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
        display.setCursor(0, 14);
        display.print(strTime);

        // if (config.dim == 2)
        // { // Auto dim timeout
        //     if (millis() > (dimTimeout + 60000))
        //     {
        //         display.dim(true);
        //     }
        //     else
        //     {
        //         display.dim(false);
        //     }
        // }
        // else if (config.dim == 3)
        // { // Dim for time
        //     if (tmstruct.tm_hour > 5 && tmstruct.tm_hour < 19)
        //     {
        //         display.dim(false);
        //     }
        //     else
        //     {
        //         display.dim(true);
        //     }
        // }

        display.setFont(&FreeSerifItalic9pt7b);
        display.setCursor(80, 28);
        display.printf("km/h");

        display.setFont(&Seven_Segment24pt7b);
        display.setCursor(70, 63);
        display.print(SB_SPEED, DEC);

        compass_label(25, 42, 19, 0.0F, WHITE);
        compass_arrow(25, 42, 16, SB_HEADING, WHITE);
        display.drawLine(0, 16, 60, 16, WHITE);
        display.drawLine(60, 16, 70, 29, WHITE);
        display.drawLine(50, 16, 60, 29, WHITE);
        display.drawLine(60, 29, 127, 29, WHITE);
        display.setFont();
    }
}
template <class Display> static void drawColour(Display &display, const fw::position::PositionData &gnss, const fw::position::UiFields &shown)
{
    int x;
    String str;

    if (gps_mode == 0)
    {
        display.fillRect(0, 0, 160, 15, WHITE);
        // display.drawRect(0, 16, 160, 64, WHITE);
        display.fillRect(0, 15, 160, 64, BLACK);

        display.setCursor(60, 7);
        display.setTextSize(1);
        display.setFont(&FreeSansBold9pt7b);
        display.setTextColor(BLACK);
        display.print("GNSS");
        display.setFont();
        display.setCursor(150, 7);
        display.print("0");

        display.setTextColor(WHITE);
        display.setCursor(3, 18);
        display.print("LAT:");
        str = uiValue(shown.location, gnss.latitude, 5);
        x = str.length() * 6;
        display.setCursor(90 - x, 18);
        display.print(str);

        display.setCursor(3, 28);
        display.print("LON:");
        str = uiValue(shown.location, gnss.longitude, 5);
        x = str.length() * 6;
        display.setCursor(90 - x, 28);
        display.print(str);

        display.drawYBitmap(120, 20, &Icon_TableB[50][0], 16, 16, ST77XX_BLUE);
        display.setCursor(140, 27);
        printSatellites(shown.quality, gnss);

        display.setCursor(3, 38);
        display.print("SPD:");
        str = uiValue(shown.motion, gnss.speedKmh(), 1, "kph");
        x = str.length() * 6;
        display.setCursor(90 - x, 38);
        display.print(str);

        display.setCursor(3, 48);
        display.print("ALT:");
        str = uiValue(shown.altitude, gnss.altitudeM(), 0, "m");
        x = str.length() * 6;
        display.setCursor(90 - x, 48);
        display.print(str);

        display.setCursor(3, 58);
        display.print("HDOP:");
        str = uiValue(shown.quality, gnss.quality.hdop(), 2);
        x = str.length() * 6;
        display.setCursor(90 - x, 58);
        display.print(str);

        display.setCursor(3, 68);
        // display.print("TIME:");
        str = uiDate(shown.date, gnss);
        display.setCursor(3, 68);
        display.print(str);
        str = uiTime(shown.time, gnss);
        x = str.length() * 6;
        display.setCursor(158 - x, 68);
        display.print(str);
    }
    else
    {
        // display.fillRect(0, 0, 160, 80, BLACK);
        display.fillScreen(ST77XX_BLACK);
        display.setTextColor(ST77XX_CYAN);
        display.drawYBitmap(120, 0, &Icon_TableB[50][0], 16, 16, ST77XX_BLUE);
        display.setCursor(140, 7);
        printSatellites(shown.quality, gnss);
        display.setTextSize(1);
        display.setFont(&FreeSansBold9pt7b);

        struct tm tmstruct;
        char strTime[10];
        tmstruct.tm_year = 0;
        getLocalTime(&tmstruct, 100);
        sprintf(strTime, "%02d:%02d:%02d", tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
        display.setCursor(0, 14);
        display.print(strTime);

        display.setFont(&FreeSerifItalic9pt7b);
        display.setCursor(90, 28);
        display.printf("km/h");

        display.setTextColor(ST77XX_RED);
        display.setFont(&Seven_Segment24pt7b);
        display.setCursor(70, 70);
        display.print(SB_SPEED, DEC);

        compass_label(30, 47, 24, 0.0F, ST77XX_GREEN);
        compass_arrow(30, 47, 20, SB_HEADING, ST77XX_GREEN);
        display.drawLine(0, 16, 70, 16, WHITE);
        display.drawLine(70, 16, 80, 29, WHITE);
        display.drawLine(60, 16, 70, 29, WHITE);
        display.drawLine(70, 29, 159, 29, WHITE);
        display.setFont();
    }
}
// Each kind of panel has a drawing of its own; only that of this build is made.
template <class Display> static void drawPanel(Display &display, const fw::position::PositionData &gnss, const fw::position::UiFields &shown)
{
    using fw::display::PanelKind;
    if constexpr (fw::display::panelKind == PanelKind::SmallOled)
        drawSmall(display, gnss, shown);
    else if constexpr (fw::display::panelKind == PanelKind::Oled)
        drawOled(display, gnss, shown);
    else
        drawColour(display, gnss, shown);
}

bool gpsDisp()
{
    // Try once per frame. A refused read shows "--" for every GNSS value,
    // never zeros or the previous frame's values.
    fw::position::PositionSnapshot position{};
    const auto status = fw::gnss::copyLatest(position);
    const auto &gnss = position.value;
    const auto shown = fw::position::uiFields(status, gnss);

    drawPanel(display, gnss, shown);
    return flushDisplay();
}

#endif
