#if defined OLED || defined ST7735_160x80
#include "main.h"
#include <TimeLib.h>
#include "../driver.h"
#include "../fonts.h"
#include "../ui.h"

bool radioDisp()
{

    // uint8 wifi = 0, k = 0, l;
    // char i;
    // char list[4];
    int x;
    String str;
    time_t upTime = now() - systemUptime;
    // String times;
    // pkgListType *ptr[100];
#ifdef OLED
#ifdef SSD1306_72x40
    display.clearDisplay();
    display.fillRect(0, 0, 72, 9, WHITE);
    display.setTextColor(BLACK);
    display.setCursor(21, 1);
    display.print("RADIO");
    display.setTextColor(WHITE);
    // str = String(config.rf_freq, 3) + " MHz";
    // x = str.length() * 6;
    // display.setCursor(126 - x, 18);
    display.setCursor(0, 12);
    display.printf("%.3f Mhz", config.rf_freq);
    display.setCursor(0, 22);
    display.printf("BW: %.1fKhz", config.rf_bw);
    int txPwr = config.rf_power + config.rf_pa;
    if (txPwr > config.rf_max_power)
        txPwr = config.rf_max_power;
    if (txPwr >= 0)
        str = "Pwr:+" + String(txPwr) + " dBm";
    else
        str = "Pwr:" + String(txPwr) + " dBm";
    x = str.length() * 6;
    display.setCursor(0, 32);
    display.print(str);
#else
    display.fillRect(0, 0, 128, 15, WHITE);
    display.drawRect(0, 16, 128, 48, WHITE);
    display.fillRect(1, 17, 126, 46, BLACK);

    display.setCursor(10, 7);
    display.setTextSize(1);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(BLACK);
    display.print("RADIO Info");
    display.setFont();
    display.setCursor(119, 7);
    display.print("5");
    display.setTextColor(WHITE);

    display.setCursor(3, 18);
    display.print("Frequency");
    str = String(config.rf_freq, 3) + " MHz";
    x = str.length() * 6;
    display.setCursor(126 - x, 18);
    display.print(str);

    display.setCursor(3, 26);
    display.print("Bandwidth");
    str = String(config.rf_bw, 2) + " Khz";
    x = str.length() * 6;
    display.setCursor(126 - x, 26);
    display.print(str);

    display.setCursor(3, 35);
    display.print("Spread Factor");
    str = String(config.rf_sf);
    x = str.length() * 6;
    display.setCursor(126 - x, 35);
    display.print(str);

    display.setCursor(3, 44);
    display.print("Coding Rate");
    str = String(config.rf_cr);
    x = str.length() * 6;
    display.setCursor(126 - x, 44);
    display.print(str);

    display.setCursor(3, 53);
    display.print("TX Power");
    // str = "V" + String(VERSION);
    int txPwr = config.rf_power + config.rf_pa;
    if (txPwr > config.rf_max_power)
        txPwr = config.rf_max_power;
    if (txPwr >= 0)
        str = "+" + String(txPwr) + " dBm";
    else
        str = String(txPwr) + " dBm";
    x = str.length() * 6;
    display.setCursor(126 - x, 53);
    display.print(str);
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
    if (config.rf_en)
        display.print("RADIO [ON]");
    else
        display.print("RADIO [OFF]");
    display.setFont();
    display.setCursor(150, 7);
    display.print("5");
    display.setTextColor(WHITE);

    display.setCursor(3, 18);
    display.print("Frequency");
    str = String(config.rf_freq, 3) + " MHz";
    x = str.length() * 6;
    display.setCursor(158 - x, 18);
    display.print(str);

    display.setCursor(3, 28);
    display.print("Bandwidth");
    str = String(config.rf_bw, 2) + " Khz";
    x = str.length() * 6;
    display.setCursor(158 - x, 28);
    display.print(str);

    display.setCursor(3, 38);
    display.print("Spread Factor");
    str = String(config.rf_sf);
    x = str.length() * 6;
    display.setCursor(158 - x, 38);
    display.print(str);

    display.setCursor(3, 48);
    display.print("Coding Rate");
    str = String(config.rf_cr);
    x = str.length() * 6;
    display.setCursor(158 - x, 48);
    display.print(str);

    display.setCursor(3, 58);
    display.print("TX Power");
    int txPwr = config.rf_power + config.rf_pa;
    if (txPwr > config.rf_max_power)
        txPwr = config.rf_max_power;
    if (txPwr >= 0)
        str = "+" + String(txPwr) + " dBm";
    else
        str = String(txPwr) + " dBm";
    x = str.length() * 6;
    display.setCursor(158 - x, 58);
    display.print(str);
    return flushDisplay();
#endif
}

#endif
