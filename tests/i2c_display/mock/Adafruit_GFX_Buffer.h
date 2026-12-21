#pragma once
#include <Adafruit_GFX.h>
#include "Adafruit_SSD1306.h"
template<class Display>
struct Adafruit_GFX_Buffer : MockOled {
    void initR(int) { framebuffer = true; ++beginCalls; }
    template<class... T> void fillScreen(T...) { draw(); }
    template<class... T> void fillRoundRect(T...) { draw(); }
    template<class... T> void sendCommand(T...) { assert(!leased); }
    void invertDisplay(bool) { assert(!leased); }
    void setAddrWindow(int, int, int, int) {}
    void enableDisplay(bool) { assert(!leased); }
    void display() { assert(!leased && framebuffer); ++flushCalls; }
};
