#include <Arduino.h>
#include "main.h"
#include "board/i2c.h"
#include "display/runtime.h"
#include "driver.h"
#include "fonts.h"

void initBootDisplay(int BootReason)
{
    if (config.oled_enable)
    {
#ifdef OLED

        // I2C0 was started right after the configuration was loaded so the
        // OLED and the IP5306 PMU share the same bus.
        // pinMode(OLED_RESET,OUTPUT);
        // digitalWrite(OLED_RESET,HIGH);
        // delay(300);

// by default, we'll generate the high voltage from the 3.3v line internally! (neat!)
#ifdef SH1106
        display.begin(SH1106_SWITCHCAPVCC, SCREEN_ADDRESS, OLED_RESET > -1);
#else
        display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS, OLED_RESET > -1, false);
#endif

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

#ifdef SSD1306_72x40
            if (config.disp_flip)
                display.setRotation(2);
            else
                display.setRotation(0);
            display.clearDisplay();
            display.drawYBitmap(0, -4, LOGO, 48, 48, WHITE);
            display.display();
            delay(1000);
            LED_Status(255, 0, 0);
            display.fillRect(50, 28, 20, 10, WHITE);
            display.display();
            delay(1000);
            LED_Status(0, 255, 0);
            display.fillRect(50, 16, 20, 10, WHITE);
            display.display();
            delay(1000);
            display.fillRect(50, 4, 20, 10, WHITE);
            display.display();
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
#else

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
            display.display();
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
            display.display();
            delay(1000);
            LED_Status(0, 255, 0);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 2");
            display.display();
            delay(1000);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 1");
            display.display();
            delay(1000);
#endif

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
        else
        {
            showDisp = true;
        }
        display.setFont();
        display.setTextColor(WHITE);
#else
#ifdef ST7735_160x80
        TFT_SPI.begin(ST7735_SCLK_Pin, -1, ST7735_MOSI_Pin, ST7735_CS_Pin);
        TFT_SPI.setFrequency(40000000);
        ledcAttach(ST7735_LED_K_Pin, 10000, 8);
        ledcWrite(ST7735_LED_K_Pin, config.disp_brightness);
        display.initR(ST7735_MODEL); // initialize a ST7735S chip, mini display
        if (config.disp_flip)
            display.setRotation(3);
        else
            display.setRotation(1);
#ifdef NV3022B3
        uint8_t madctl = 0;
        madctl = ST77XX_MADCTL_MY | ST77XX_MADCTL_RGB;
        display.sendCommand(ST77XX_MADCTL, &madctl, 1);
        display.invertDisplay(true);
#else
        display.invertDisplay(false);
#endif
        display.setAddrWindow(0, 0, 160, 80);
        display.enableDisplay(true);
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
        else
        {
            showDisp = true;
        }
        LED_Status(0, 0, 0);
#endif

#endif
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

#ifdef OLED
void showFactoryResetMessage()
{
    display.clearDisplay();
#ifdef SSD1306_72x40
    display.setCursor(5, 25);
    display.print("RST!");
#else
    display.setCursor(10, 22);
    display.print("Factory Reset!");
#endif
    display.display();
}
#endif

void finishBootDisplay()
{
    if (config.oled_enable)
    {
#ifdef OLED
        if (xSemaphoreTake(i2c0_mutex, pdMS_TO_TICKS(200)) == pdTRUE)
        {
            display.clearDisplay();
            display.setTextSize(1);
            display.display();
            xSemaphoreGive(i2c0_mutex);
        }
#elif defined(ST7735_160x80)
        display.fillScreen(ST77XX_BLACK);
        display.setTextSize(1);
        display.display();
#endif
    }

    showDisp = true;
    oledSleepTimeout = millis() + (config.oled_timeout * 1000);
}
