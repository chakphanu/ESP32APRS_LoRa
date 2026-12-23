#include "display/present.h"

#include "main.h"
#include "network/wifi.h"
#include <WiFi.h>
#include "../driver.h"
#include "../fonts.h"
#include "../ui.h"

template <class Display> static void drawSmall(Display &display)
{
    String str;

    display.clearDisplay();
    // display.drawRect(0, 0, 72, 40, WHITE);
    display.fillRect(0, 0, 72, 9, WHITE);
    // display.fillRect(1, 17, 126, 46, BLACK);
    display.setTextColor(BLACK);
    display.setCursor(25, 1);
    display.print("WiFi");
    display.setTextColor(WHITE);
    display.setCursor(6, 10);
    display.print("IP Address");
    str = String(WiFi.localIP().toString());
    // x = str.length() * 6;
    // display.setCursor(126 - x, 44);
    display.setCursor(0, 20);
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
    display.print("WiFi Info");
    display.setFont();
    display.setCursor(119, 7);
    display.print("6");
    display.setTextColor(WHITE);

    display.setCursor(3, 18);
    display.print("MODE");
    str = "OFF";
    if (wifiModeEffective() == WIFI_STA_FIX)
    {
        str = "STA";
    }
    else if (wifiModeEffective() == WIFI_AP_FIX)
    {
        str = "AP";
    }
    else if (wifiModeEffective() == WIFI_AP_STA_FIX)
    {
        str = "AP+STA";
    }
    x = str.length() * 6;
    display.setCursor(126 - x, 18);
    display.print(str);

    display.setCursor(3, 26);
    display.print("SSID");
    // Arduino 3.3.13 gives the configured name also while the station is not connected.
    str = WiFi.isConnected() ? WiFi.SSID().substring(0, 15) : String();
    x = str.length() * 6;
    display.setCursor(126 - x, 26);
    display.print(str);

    display.setCursor(3, 35);
    display.print("RSSI:");
    str = String(WiFi.RSSI()) + "dBm";
    x = str.length() * 6;
    display.setCursor(126 - x, 35);
    display.print(str);

    display.setCursor(3, 44);
    display.print("IP:");
    str = String(WiFi.localIP().toString());
    x = str.length() * 6;
    display.setCursor(126 - x, 44);
    display.print(str);

    display.setCursor(3, 53);
    display.print("MAC");
    str = String(WiFi.macAddress());
    x = str.length() * 6;
    display.setCursor(126 - x, 53);
    display.print(str);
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
    if (manualWiFi)
        display.print("WiFi [ON]");
    else
        display.print("WiFi [OFF]");
    display.setFont();
    display.setCursor(150, 7);
    display.print("6");
    display.setTextColor(WHITE);

    display.setCursor(3, 18);
    display.print("MODE");
    str = "OFF";
    if (wifiModeEffective() == WIFI_STA_FIX)
    {
        str = "STA";
    }
    else if (wifiModeEffective() == WIFI_AP_FIX)
    {
        str = "AP";
    }
    else if (wifiModeEffective() == WIFI_AP_STA_FIX)
    {
        str = "AP+STA";
    }
    x = str.length() * 6;
    display.setCursor(158 - x, 18);
    display.print(str);

    display.setCursor(3, 28);
    display.print("SSID");
    // Arduino 3.3.13 gives the configured name also while the station is not connected.
    str = WiFi.isConnected() ? WiFi.SSID().substring(0, 15) : String();
    x = str.length() * 6;
    display.setCursor(158 - x, 28);
    display.print(str);

    display.setCursor(3, 38);
    display.print("RSSI:");
    str = String(WiFi.RSSI()) + "dBm";
    x = str.length() * 6;
    display.setCursor(158 - x, 38);
    display.print(str);

    display.setCursor(3, 48);
    display.print("IP:");
    str = String(WiFi.localIP().toString());
    x = str.length() * 6;
    display.setCursor(158 - x, 48);
    display.print(str);

    display.setCursor(3, 58);
    display.print("AP_IP:");
    str = String(WiFi.softAPIP().toString());
    x = str.length() * 6;
    display.setCursor(158 - x, 58);
    display.print(str);

    display.setCursor(3, 68);
    display.print("MAC");
    str = String(WiFi.macAddress());
    x = str.length() * 6;
    display.setCursor(158 - x, 68);
    display.print(str);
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

bool wifiDisp()
{
    drawPanel(display);
    return flushDisplay();
}
