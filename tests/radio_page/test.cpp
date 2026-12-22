// src/display/screens/radio.cpp: a radio that waits for a setting sends nothing, so the page
// names the setting where the power is otherwise.
#include "main.h"
#include "commands/setting_commands.h"
#include "display/driver.h"
#include "display/fonts.h"
#include "display/ui.h"
#include "radio/setup.h"
#include <cassert>

bool leased = false, beginSuccess = true, framebuffer = true;
int marks, beginCalls, flushCalls, commandCalls, drawCalls, unauthorized;
std::vector<std::string> printed;
Configuration config;
time_t systemUptime = 0;
const GFXfont FreeSansBold9pt7b{};
#ifdef OLED
Adafruit_SSD1306 display;
bool flushDisplay() { return true; }
#else
GFXBuffer_t display;
void drawWarningMark() {}
#endif

static bool held = false;
static const char *unfit = nullptr;
bool fw::radio::setupHeld(uint8_t channel) { return channel == 1 && held; }
const char *fw::radio::unfitSetting(uint8_t channel) { return channel == 1 ? unfit : nullptr; }
const char *fw::at::radioSettingName(const char *key) { return !strcmp(key, "bandwidth") ? "BW" : key; }

static std::string page()
{
    printed.clear();
    assert(radioDisp());
    std::string all;
    for (const std::string &text : printed)
        all += text + "|";
    return all;
}
static bool has(const std::string &all, const char *text) { return all.find(text) != std::string::npos; }

int main()
{
    assert(has(page(), "+10 dBm|") && !has(page(), "BW|"));
    // Older firmware has stored it, and the radio works with it.
    unfit = "bandwidth";
    assert(has(page(), "+10 dBm|"));
    held = true;
    assert(!has(page(), "dBm") && has(page(), "BW|"));
    unfit = nullptr; // Between two looks at it.
    assert(has(page(), "+10 dBm|"));
}
