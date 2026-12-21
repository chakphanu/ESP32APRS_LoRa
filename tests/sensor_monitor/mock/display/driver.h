#pragma once

#include "Arduino.h"

constexpr int WHITE = 1;
constexpr int BLACK = 0;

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
