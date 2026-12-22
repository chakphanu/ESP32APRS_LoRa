// The real drawing library on a framebuffer that the test can read.
#pragma once
#include <Adafruit_GFX.h>
#include <vector>

// The space of one character.
struct Cell
{
    int x, y, w, h;
    size_t text; // Index of its text.

    bool meets(const Cell &o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
};

struct Text
{
    int x, y;
    const GFXfont *font;
    int size;
    unsigned color;
    std::string text;
    bool overlaps; // A character takes space of an earlier text.
    bool cut;      // A character leaves the panel at a side.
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
        if (texts.empty() || getCursorX() != nextX || getCursorY() != nextY || texts.back().font != gfxFont || texts.back().size != textsize_x ||
            texts.back().color != textcolor)
            texts.push_back({getCursorX(), getCursorY(), gfxFont, textsize_x, textcolor, "", false, false});
        texts.back().text += char(c);
        const size_t n = Adafruit_GFX::write(c);
        nextX = getCursorX();
        nextY = getCursorY();
        if (c > ' ' && c <= '~')
            place(c);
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
        cells.clear();
        nextX = nextY = INT32_MIN;
    }

    std::vector<uint16_t> pixels;
    std::vector<Text> texts;
    unsigned flushes = 0;

private:
    // Called after the character, as it may have gone to the next line.
    void place(uint8_t c)
    {
        Cell cell{nextX - 6 * textsize_x, nextY, 5 * textsize_x, 8 * textsize_y, texts.size() - 1};
        if (gfxFont)
        {
            const GFXglyph &glyph = gfxFont->glyph[c - gfxFont->first];
            cell = {nextX - glyph.xAdvance + glyph.xOffset, nextY + glyph.yOffset, glyph.width, glyph.height, cell.text};
        }
        if (cell.y >= height())
            return; // Below the panel.
        Text &text = texts.back();
        text.cut |= cell.x < 0 || cell.x + cell.w > width();
        for (const Cell &other : cells)
            text.overlaps |= other.text != cell.text && other.meets(cell);
        cells.push_back(cell);
    }

    std::vector<Cell> cells;
    int nextX = INT32_MIN, nextY = INT32_MIN;
};
