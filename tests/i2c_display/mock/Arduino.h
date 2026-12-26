#pragma once
#define PROGMEM
#include <cassert>
#include <cstdint>
#include <string>
#include <cstdio>

class String : public std::string {
public:
    using std::string::string;
    String(const std::string &s) : std::string(s) {}
    String(int value, int = 10) : std::string(std::to_string(value)) {}
    String(unsigned value, int) : std::string(std::to_string(value)) {}
    String(float value, int decimals) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.*f", decimals, value);
        assign(buf);
    }
};
constexpr int DEC = 10;
struct MockEsp {
    unsigned getFreeHeap() { return 4096; }
    unsigned getHeapSize() { return 8192; }
    unsigned getFreePsram() { return 4096; }
    unsigned getPsramSize() { return 8192; }
};
extern MockEsp ESP;
constexpr int ESP_RST_DEEPSLEEP = 8;
int esp_reset_reason();
extern unsigned long clockMs;
extern bool leased;
unsigned long millis();
void delay(unsigned long ms);
void LED_Status(int, int, int);
#define VERSION "test"
#define VERSION_BUILD "0"
