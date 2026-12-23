#include <Arduino.h>
#include "main.h"
#include "display/runtime.h"
#include "display/present.h"
#include "driver.h"
#include "fonts.h"
#include "logo.h"

#ifdef OLED
namespace {
void drawSmallCountdown()
{
            if (config.disp_flip)
                display.setRotation(2);
            else
                display.setRotation(0);
            display.clearDisplay();
            display.drawYBitmap(0, -4, LOGO, 48, 48, WHITE);
            flushDisplay();
            delay(1000);
            LED_Status(255, 0, 0);
            display.fillRect(50, 28, 20, 10, WHITE);
            flushDisplay();
            delay(1000);
            LED_Status(0, 255, 0);
            display.fillRect(50, 16, 20, 10, WHITE);
            flushDisplay();
            delay(1000);
            display.fillRect(50, 4, 20, 10, WHITE);
            flushDisplay();
            delay(1000);
            // display.clearDisplay();
            // display.setCursor(3, 19);
            // display.printf("V%s%c", VERSION, VERSION_BUILD);
            // display.setCursor(5, 38);
            // display.print("@2024");
            // display.display();
            // delay(1000);
// display.drawYBitmap(0, 0, LOGO, 48, 48, WHITE);
// delay(3000);
}
void drawLargeCountdown()
{
            display.setCursor(0, 15);
            display.print("APRS");
            display.setCursor(65, 32);
            display.print("LoRa");
            display.drawYBitmap(0, 16, LOGO, 48, 48, WHITE);
            display.drawRoundRect(52, 16, 75, 22, 3, WHITE);

            display.setFont();
            display.setTextColor(WHITE);

            display.setCursor(60, 5);
            display.printf("FW Ver %s%s", VERSION, VERSION_BUILD);
            display.setCursor(52, 42);
            display.print("BOOT Wait");
            flushDisplay();
            // display.setCursor(60, 40);
            // display.printf("FW Ver %s%c", VERSION, VERSION_BUILD);
            // display.setCursor(65, 5);
            // display.print("Copy@2024");
            // display.display();

            delay(1000);
            LED_Status(255, 0, 0);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 3");
            flushDisplay();
            delay(1000);
            LED_Status(0, 255, 0);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 2");
            flushDisplay();
            delay(1000);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 1");
            flushDisplay();
            delay(1000);
}
void drawBootCountdown()
{
    if constexpr (fw::display::panelKind == fw::display::PanelKind::SmallOled)
        drawSmallCountdown();
    else
        drawLargeCountdown();
}

// False: without a display, and the start is over.
bool showBootScreen(int BootReason)
{
        if (!initializeOled(BootReason != ESP_RST_DEEPSLEEP && config.disp_flip ? 2 : 0))
        {
            // Keep the boot button countdown even when the display is unavailable.
            if (BootReason != ESP_RST_DEEPSLEEP)
            {
                delay(1000);
                LED_Status(255, 0, 0);
                delay(1000);
                LED_Status(0, 255, 0);
                delay(2000);
            }
            LED_Status(0, 0, 0);
            return false;
        }

        // Initialising the UI will init the display too.
        if (BootReason != ESP_RST_DEEPSLEEP)
        {
            if (config.disp_flip)
                display.setRotation(2);
            else
                display.setRotation(0);
            display.clearDisplay();
            display.setTextColor(WHITE);

            display.setTextSize(1);
            display.setFont(&FreeSansBold9pt7b);

            drawBootCountdown();

            //             if (digitalRead(BOOT_PIN) == LOW)
            //             {
            //                 defaultConfig();
            //                 log_d("Manual Default configure!");
            // #ifdef OLED
            //                 display.clearDisplay();
            // #ifdef SSD1306_72x40
            //                 display.setCursor(5, 25);
            //                 display.print("RST!");
            // #else
            //                 display.setCursor(10, 22);
            //                 display.print("Factory Reset!");
            // #endif
            //                 display.display();
            // #endif
            //                 while (digitalRead(BOOT_PIN) == LOW)
            //                 {
            //                     delay(500);
            //                     LED_Status(255, 255, 255);
            //                     delay(500);
            //                     LED_Status(0, 0, 0);
            //                 }
            //             }
        }
        display.setFont();
        display.setTextColor(WHITE);
    return true;
}
constexpr bool smallPanel = fw::display::panelKind == fw::display::PanelKind::SmallOled;
constexpr int resetX = smallPanel ? 5 : 10, resetY = smallPanel ? 25 : 22;
constexpr const char *resetText = smallPanel ? "RST!" : "Factory Reset!";

void blankPanel()
{
    if (oledInitialized())
    {
        display.clearDisplay();
        display.setTextSize(1);
        flushDisplay();
    }
}
} // namespace

void showFactoryResetMessage()
{
    if (!oledInitialized())
        return;
    display.clearDisplay();
    display.setCursor(resetX, resetY);
    display.print(resetText);
    flushDisplay();
}
#endif

#ifdef ST7735_160x80
namespace {
void setColours()
{
    if constexpr (fw::display::nv3022b3)
    {
        uint8_t madctl = 0;
        madctl = ST77XX_MADCTL_MY | ST77XX_MADCTL_RGB;
        display.sendCommand(ST77XX_MADCTL, &madctl, 1);
        display.invertDisplay(true);
    }
    else
        display.invertDisplay(false);
}

} // namespace

void setPanelLight(uint8_t value) { ledcWrite(fw::board::profile.panel.light, value); }

void setUpTft()
{
    display.initR(ST7735_MODEL); // initialize a ST7735S chip, mini display
    if (config.disp_flip)
        display.setRotation(3);
    else
        display.setRotation(1);
    setColours();
    display.setAddrWindow(0, 0, 160, 80);
    display.enableDisplay(true);
}

namespace {
bool showBootScreen(int BootReason)
{
        constexpr const fw::board::Panel &panel = fw::board::profile.panel;
        TFT_SPI.begin(panel.sclk, -1, panel.mosi, panel.cs);
        TFT_SPI.setFrequency(40000000);
        ledcAttach(panel.light, 10000, 8);
        lightDisplay();
        setUpTft();
        if (BootReason != ESP_RST_DEEPSLEEP)
        {
            display.fillScreen(ST77XX_BLACK);
            display.setTextSize(1);
            display.setFont(&FreeSansBold9pt7b);

            display.setTextColor(ST77XX_YELLOW);
            display.setCursor(10, 15);
            display.print("APRS");
            display.fillRoundRect(72, 16, 75, 22, 3, ST77XX_WHITE);
            display.setTextColor(ST77XX_RED);
            display.setCursor(85, 32);
            display.print("LoRa");
            display.drawYBitmap(10, 26, LOGO, 48, 48, ST77XX_BLUE);
            // display.drawRoundRect(72, 16, 75, 22, 3, ST77XX_WHITE);

            display.setFont();
            display.setTextColor(ST77XX_GREEN);

            display.setCursor(80, 50);
            display.printf("FW Ver %s%s", VERSION, VERSION_BUILD);
            display.setCursor(85, 5);
            display.print("Copy@2024");
            display.display();

            delay(1000);
            LED_Status(255, 0, 0);
            display.fillRect(69, 59, 50, 8, 0);
            display.setCursor(90, 60);
            display.print("3 Sec");
            display.display();

            delay(1000);
            // digitalWrite(LED_RX, HIGH);
            LED_Status(0, 255, 0);
            display.fillRect(69, 59, 50, 8, 0);
            display.setCursor(90, 60);
            display.print("2 Sec");
            display.display();

            delay(1000);
            LED_Status(0, 0, 255);
            display.fillRect(69, 59, 50, 8, 0);
            display.setCursor(90, 60);
            display.print("1 Sec");
            display.display();

            delay(1000);
            LED_Status(0, 0, 0);

            //             if (digitalRead(BOOT_PIN) == LOW)
            //             {
            //                 defaultConfig();
            //                 log_d("Manual Default configure!");
            // #ifdef ST7735_160x80
            //                 display.fillRect(69, 59, 50, 8, 0);
            //                 display.setCursor(70, 60);
            //                 display.print("Factory Reset!");
            //                 display.display();
            // #endif
            //                 while (digitalRead(BOOT_PIN) == LOW)
            //                 {
            //                     delay(500);
            //                     LED_Status(255, 255, 255);
            //                     delay(500);
            //                     LED_Status(0, 0, 0);
            //                 }
            //             }
        }
        LED_Status(0, 0, 0);
    return true;
}
void blankPanel()
{
    display.fillScreen(ST77XX_BLACK);
    display.setTextSize(1);
    display.display();
}
} // namespace
#endif

#if !FW_HAS_DISPLAY
namespace {
bool showBootScreen(int) { return true; }
void blankPanel() {}
} // namespace
#endif

void initBootDisplay(int BootReason)
{
    if (config.oled_enable)
    {
        if (!showBootScreen(BootReason))
            return;
    }
    else
    {
        if (!config.pwr_en)
        {
            LED_Status(200, 0, 0);
            delay(1000);
            LED_Status(0, 200, 0);
            delay(1000);
            LED_Status(0, 0, 200);
            delay(1000);
        }
    }
    LED_Status(0, 0, 0);
}

void finishBootDisplay()
{
    if (config.oled_enable)
    {
        if constexpr (fw::display::present)
        {
            // Only now, as the button for the factory settings may have changed the mode.
            if (esp_reset_reason() != ESP_RST_DEEPSLEEP)
                showStartWarning();
        }
        blankPanel();
    }

    if constexpr (fw::display::present)
        startDisplay();
}
