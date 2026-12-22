// The warning of the display on the real drawing library: where the mark is, that
// nothing hides it, and that the text of the start fits.
#include <Arduino.h>
#include "config.h"
#include "driver.h"

#include <cassert>
#include <set>

Configuration config;
Screen display(SCREEN_WIDTH, SCREEN_HEIGHT);
static unsigned long waited = 0;
void delay(unsigned long ms) { waited += ms; }
#ifdef OLED
static bool panelReady = true;
bool oledInitialized() { return panelReady; }
bool flushDisplay()
{
    drawWarningMark();
    display.display();
    return true;
}
#endif

int main()
{
    const auto warned = [](uint16_t under) {
        display.fillScreen(under);
        display.setCursor(5, 7);
        display.setTextColor(WHITE);
        flushDisplay();
        assert(display.getCursorX() == 5 && display.getCursorY() == 7);
        std::set<std::pair<int, int>> changed;
        for (int y = 0; y < SCREEN_HEIGHT; ++y)
            for (int x = 0; x < SCREEN_WIDTH; ++x)
                if (display.pixels[y * SCREEN_WIDTH + x] != under)
                    changed.insert({x, y});
        return changed;
    };
    for (const auto mode : {fw::CommandMode::Off, fw::CommandMode::Signed})
    {
        config.message_commands = mode;
        assert(warned(BLACK).empty() && warned(WHITE).empty());
        showStartWarning();
        assert(!waited && display.texts.empty());
    }
    config.message_commands = fw::CommandMode::Insecure;
    // It can be seen on the title bar of a page and on the black ground of a popup.
    for (const uint16_t under : {uint16_t(BLACK), uint16_t(WHITE)})
    {
        const auto mark = warned(under);
        assert(mark.size() >= 6);
        // Above the number of the page, which begins in line 7.
        for (const auto &[x, y] : mark)
            assert(x >= SCREEN_WIDTH - 15 && y < 7);
        assert(warned(under) == mark);
    }
    display.clearTexts();
    showStartWarning();
    assert(waited == 5000 && display.texts.size() >= 4);
    for (const Text &text : display.texts)
        assert(!text.cut && !text.overlaps && text.y + 8 <= SCREEN_HEIGHT);
    // The mark lies on the text too, but may not cover a letter of it.
    for (const Text &text : display.texts)
        assert(text.y >= 7 || text.x + int(text.text.size()) * 6 <= SCREEN_WIDTH - (SCREEN_WIDTH < 100 ? 3 : 15));
#ifdef OLED
    panelReady = false;
    showStartWarning();
    assert(waited == 5000);
#endif
    puts("Warning of the display passed");
}
