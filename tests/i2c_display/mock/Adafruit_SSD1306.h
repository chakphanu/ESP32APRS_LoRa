#pragma once
#include <Adafruit_GFX.h>
#include <Wire.h>
#include <vector>
constexpr int SSD1306_SWITCHCAPVCC = 2;
extern bool beginSuccess;
extern int beginCalls, flushCalls, commandCalls, drawCalls, unauthorized;
extern bool framebuffer;
extern int marks;
extern std::vector<std::string> printed;
inline void draw() {
    assert(framebuffer && !leased);
    ++drawCalls;
}
struct MockOled {
    bool panelOn = false;
    std::string characters;
    uint8_t rotation = 0;
    void setRotation(int value) { rotation = value; }
    uint8_t getRotation() const { return rotation; }
    void setFont(const GFXfont * = nullptr) {}
    void setTextColor(int) {}
    void setCursor(int, int) {}
    void setTextSize(int) {}
    void clearDisplay() { draw(); }
    template<class... T> void drawYBitmap(T...) { draw(); }
    template<class... T> void fillRect(T...) { draw(); }
    template<class... T> void drawBitmap(T...) { draw(); ++marks; }
    template<class... T> void drawRect(T...) { draw(); }
    template<class... T> void drawLine(T...) { draw(); }
    template<class... T> void fillRoundRect(T...) { draw(); }
    template<class... T> void drawRoundRect(T...) { draw(); }
    void print(char value) { draw(); characters += value; }
    void print(const String &text) { draw(); printed.push_back(text); }
    template<class... T> void print(T...) { draw(); }
    template<class... T> void printf(T...) { draw(); }
    void display() {
        ++flushCalls;
        unauthorized += !leased;
        assert(framebuffer);
    }
    void command(uint8_t value) {
        assert(value == 0xE4 || value == 0xAE || value == 0xAF);
        if (value == 0xE4)
            ++commandCalls;
        else
            panelOn = value == 0xAF;
        unauthorized += !leased;
    }
};
struct Adafruit_SSD1306 : MockOled {
    Adafruit_SSD1306() = default; // For a test that makes the object itself.
    Adafruit_SSD1306(int, int, TwoWire *, int) {}
    bool begin(uint8_t vcc, uint8_t address, bool, bool peripheral) {
        assert(vcc == SSD1306_SWITCHCAPVCC && address == 0x3C && !peripheral);
        ++beginCalls;
        unauthorized += !leased;
        framebuffer = panelOn = beginSuccess;
        return beginSuccess;
    }
    uint8_t *getBuffer() { return nullptr; }
    void ssd1306_command(uint8_t value) { command(value); }
};
