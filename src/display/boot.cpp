#include <Arduino.h>
#include "main.h"
#include "display/runtime.h"
#include "display/present.h"
#include "driver.h"
#include "fonts.h"
#include "logo.h"

#if FW_HAS_DISPLAY
namespace {
constexpr bool smallPanel = fw::display::panelKind == fw::display::PanelKind::SmallOled;
constexpr int resetX = smallPanel ? 5 : 10, resetY = smallPanel ? 25 : 22;
constexpr const char *resetText = smallPanel ? "RST!" : "Factory Reset!";

template <class Display> void drawSmallCountdown(Display &display)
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
}

template <class Display> void drawLargeCountdown(Display &display)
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

// False: without a display, and the start is over.
template <class Display> bool showOledBoot(Display &display, int BootReason)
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

        if constexpr (smallPanel)
            drawSmallCountdown(display);
        else
            drawLargeCountdown(display);
    }
    display.setFont();
    display.setTextColor(WHITE);
    return true;
}

template <class Display> bool showColourBoot(Display &display, int BootReason)
{
    startTft();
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
    }
    LED_Status(0, 0, 0);
    return true;
}

template <class Display> bool showBootScreen(Display &display, int BootReason)
{
    if constexpr (fw::display::st7735)
        return showColourBoot(display, BootReason);
    else
        return showOledBoot(display, BootReason);
}

template <class Display> void blankPanel(Display &display)
{
    if constexpr (fw::display::st7735)
    {
        display.fillScreen(ST77XX_BLACK);
        display.setTextSize(1);
        display.display();
    }
    else if (oledInitialized())
    {
        display.clearDisplay();
        display.setTextSize(1);
        flushDisplay();
    }
}

template <class Display> void drawResetMessage(Display &display)
{
    if constexpr (fw::display::oled)
    {
        if (!oledInitialized())
            return;
        display.clearDisplay();
        display.setCursor(resetX, resetY);
        display.print(resetText);
        flushDisplay();
    }
}

bool showBootScreen(int BootReason) { return showBootScreen(display, BootReason); }
void blankPanel() { blankPanel(display); }
} // namespace

void showFactoryResetMessage() { drawResetMessage(display); }
#else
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
