// The real drawing library on a framebuffer that the test can read.
#pragma once
#include <Adafruit_GFX.h>
#include <vector>

struct Text
{
    int x, y;
    const GFXfont *font;
    unsigned color;
    std::string text;
};

class Screen : public Adafruit_GFX
{
public:
    Screen(int width, int height) : Adafruit_GFX(width, height), pixels(width * height) {}

    void drawPixel(int16_t x, int16_t y, uint16_t color) override
    {
        if (x >= 0 && x < width() && y >= 0 && y < height())
            pixels[y * width() + x] = color;
    }

    using Print::write;
    // Characters that follow each other in one style make one text.
    size_t write(uint8_t c) override
    {
        if (texts.empty() || getCursorX() != nextX || getCursorY() != nextY || texts.back().font != gfxFont ||
            texts.back().color != textcolor)
            texts.push_back({getCursorX(), getCursorY(), gfxFont, textcolor, ""});
        texts.back().text += char(c);
        const size_t n = Adafruit_GFX::write(c);
        nextX = getCursorX();
        nextY = getCursorY();
        return n;
    }

    // Adafruit_SSD1306 and the TFT buffer.
    void clearDisplay() { fillScreen(0); }
    void display() { ++flushes; }
    void ssd1306_command(uint8_t) {}
    bool wraps() const { return wrap; }
    void clearTexts()
    {
        texts.clear();
        nextX = nextY = INT32_MIN;
    }

    std::vector<uint16_t> pixels;
    std::vector<Text> texts;
    unsigned flushes = 0;

private:
    int nextX = INT32_MIN, nextY = INT32_MIN;
};
