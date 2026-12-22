#include "display/present.h"

#if FW_HAS_DISPLAY
#include "main.h"
#include <TimeLib.h>
#include "commands/setting_commands.h"
#include "radio/setup.h"
#include "../driver.h"
#include "../fonts.h"
#include "../power_text.h"
#include "../ui.h"

// The setting for which the radio waits before it sends again, or null.
static const char *waitsFor()
{
    const char *const unfit = fw::radio::setupHeld(1) ? fw::radio::unfitSetting(1) : nullptr;
    return unfit ? fw::at::radioSettingName(unfit) : nullptr;
}

// What it sends with, if it does.
static fw::display::PowerText transmitPower()
{
    if (const char *const setting = waitsFor())
    {
        fw::display::PowerText text{"Waits for", ""};
        snprintf(text.power, sizeof(text.power), "%s", setting);
        return text;
    }
    return fw::display::powerText(1, config.rf.power, config.rf.pa, config.rf.max_power);
}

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
    // str = String(config.rf.freq, 3) + " MHz";
    // x = str.length() * 6;
    // display.setCursor(126 - x, 18);
    display.setCursor(0, 12);
    display.printf("%.3f Mhz", config.rf.freq);
    display.setCursor(0, 22);
    display.printf("BW: %.1fKhz", config.rf.bw);
    const char *const setting = waitsFor();
    str = setting ? "Wait:" + String(setting) : "Pwr:" + String(transmitPower().power);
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
    str = String(config.rf.freq, 3) + " MHz";
    x = str.length() * 6;
    display.setCursor(126 - x, 18);
    display.print(str);

    display.setCursor(3, 26);
    display.print("Bandwidth");
    str = String(config.rf.bw, 2) + " Khz";
    x = str.length() * 6;
    display.setCursor(126 - x, 26);
    display.print(str);

    display.setCursor(3, 35);
    display.print("Spread Factor");
    str = String(config.rf.sf);
    x = str.length() * 6;
    display.setCursor(126 - x, 35);
    display.print(str);

    display.setCursor(3, 44);
    display.print("Coding Rate");
    str = String(config.rf.cr);
    x = str.length() * 6;
    display.setCursor(126 - x, 44);
    display.print(str);

    display.setCursor(3, 53);
    const auto txPower = transmitPower();
    display.print(txPower.label);
    str = txPower.power;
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
    if (config.rf.en)
        display.print("RADIO [ON]");
    else
        display.print("RADIO [OFF]");
    display.setFont();
    display.setCursor(150, 7);
    display.print("5");
    display.setTextColor(WHITE);

    display.setCursor(3, 18);
    display.print("Frequency");
    str = String(config.rf.freq, 3) + " MHz";
    x = str.length() * 6;
    display.setCursor(158 - x, 18);
    display.print(str);

    display.setCursor(3, 28);
    display.print("Bandwidth");
    str = String(config.rf.bw, 2) + " Khz";
    x = str.length() * 6;
    display.setCursor(158 - x, 28);
    display.print(str);

    display.setCursor(3, 38);
    display.print("Spread Factor");
    str = String(config.rf.sf);
    x = str.length() * 6;
    display.setCursor(158 - x, 38);
    display.print(str);

    display.setCursor(3, 48);
    display.print("Coding Rate");
    str = String(config.rf.cr);
    x = str.length() * 6;
    display.setCursor(158 - x, 48);
    display.print(str);

    display.setCursor(3, 58);
    const auto txPower = transmitPower();
    display.print(txPower.label);
    str = txPower.power;
    x = str.length() * 6;
    display.setCursor(158 - x, 58);
    display.print(str);
    return flushDisplay();
#endif
}

#endif
