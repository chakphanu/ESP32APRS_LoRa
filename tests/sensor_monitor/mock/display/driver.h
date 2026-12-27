#pragma once

#include "Arduino.h"
#include "display/present.h"

constexpr int WHITE = 1;
constexpr int BLACK = 0;

inline constexpr bool smallPanel = fw::display::panelKind == fw::display::PanelKind::SmallOled;
inline constexpr int SCREEN_WIDTH = smallPanel ? 72 : 128;
inline constexpr int SCREEN_HEIGHT = smallPanel ? 40 : 64;

struct DisplayMock {
    void clearDisplay() {}
    void fillRect(int, int, int, int, int) {}
    void drawRect(int, int, int, int, int) {}
    void setTextColor(int) {}
    void setCursor(int x, int y);
    void setTextSize(int) {}
    void setFont(const void * = nullptr) {}
    void print(const String &value);
    void printf(const char *format, int value);
};

extern DisplayMock display;
bool flushDisplay();
