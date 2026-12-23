#pragma once
#include "Adafruit_SSD1306.h"
constexpr int SH1106_SWITCHCAPVCC = 2;
struct Adafruit_SH1106 : MockOled {
    Adafruit_SH1106() = default; // For a test that makes the object itself.
    explicit Adafruit_SH1106(int) {}
    void begin(uint8_t vcc, uint8_t address, bool) {
        assert(vcc == SH1106_SWITCHCAPVCC && address == 0x3C);
        ++beginCalls;
        unauthorized += !leased;
        framebuffer = panelOn = true;
    }
    void SH1106_command(uint8_t value) { command(value); }
};
