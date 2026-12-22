// Draw every packet of packets.txt with the real popup code and the real
// drawing library. The output lists the texts with place, font and colour, and
// a hash of all pixels, which also covers the lines, icons and the compass.
#include "main.h"
#include "driver.h"
#include "fonts.h"
#include "parse_aprs.h"
#include "position/ui.h"
#include "ui.h"

#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <tuple>

Configuration config;
int16_t SB_HEADING;
int timeHalfSec;
ParseAPRS aprsParse;
Screen display(SCREEN_WIDTH, SCREEN_HEIGHT);

static bool haveBase;
static double baseLatitude, baseLongitude;
static unsigned long now = 1000;

unsigned long millis() { return now; }
#ifdef OLED
static bool panelReady = true, busFree = true;
bool oledInitialized() { return panelReady; }
bool sendOledCommand(uint8_t) { return busFree; }
bool flushDisplay()
{
    display.flushes += busFree;
    return busFree;
}
#else
void drawWarningMark() {} // See ../display_warning.
#endif

bool fw::position::captureUiBasePosition(double &latitude, double &longitude)
{
    if (haveBase)
        latitude = baseLatitude, longitude = baseLongitude;
    return haveBase;
}

static bool haveEquation;
static float equation[3];

// Telemetry of the packet with names for some channels, and one equation for all.
// tests/packet_history checks the real one.
bool displayTelemetry(TelemetryType &row, const char *raw, size_t length, const pbuf_t &frame)
{
    row = {};
    fw::aprs::telemetryOwner(fw::aprs::tnc2Payload(raw, length), row.owner);
    row.seq = frame.telemetry.seq;
    row.ch_mask = frame.telemetry.valid;
    row.bits_valid = frame.telemetry.bits_set;
    row.BITS = frame.telemetry.bits;
    row.EQNS_FLAG = haveEquation;
    for (int i = 0; i < 5; ++i)
    {
        row.VAL[i] = frame.telemetry.val[i];
        snprintf(row.PARM[i], sizeof(row.PARM[i]), i ? "CH%d" : "Battery", i + 1);
        strcpy(row.UNIT[i], i ? "" : "Volt");
        std::copy(equation, equation + 3, row.EQNS + 3 * i);
    }
    return frame.flags & F_TLM;
}

static std::string unescape(const std::string &text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '\\')
            out += text[i];
        else if (text[++i] == 'x')
        {
            out += char(std::stoi(text.substr(i + 1, 2), nullptr, 16));
            i += 2;
        }
        else
            out += text[i] == 'n' ? '\n' : text[i];
    }
    return out;
}

// What the page before the popup left behind.
static void leftovers()
{
    display.fillScreen(WHITE);
    display.setFont();
    display.setTextColor(WHITE);
    display.setTextSize(1);
    display.setTextWrap(true);
    display.setCursor(30, 30);
    display.clearTexts();
    display.flushes = 0;
    now += 1000;
    timeHalfSec = 0;
    backlight = 0;
}

static uint32_t pixelHash(uint32_t hash = 2166136261u)
{
    for (const uint16_t pixel : display.pixels)
        hash = (hash ^ pixel) * 16777619u;
    return hash;
}

static void report(PopupResult result)
{
    static const char *const names[] = {"deferred", "skipped", "rendered"};
    assert(display.flushes == (result == PopupResult::Rendered));
    if (result != PopupResult::Rendered)
    {
        puts(names[int(result)]);
        return;
    }
    assert(timeHalfSec == int(now) + config.dispDelay * 1000);
    assert(display.wraps());
#ifdef ST7735_160x80
    assert(backlight == config.disp_brightness);
#endif
    printf("rendered %08x\n", unsigned(pixelHash()));
    // The order of drawing does not matter, the pixels tell if texts overlap.
    std::stable_sort(display.texts.begin(), display.texts.end(),
                     [](const Text &a, const Text &b) { return std::tie(a.y, a.x) < std::tie(b.y, b.x); });
    for (auto &text : display.texts)
    {
        // A line break at the end moves only the cursor.
        while (!text.text.empty() && strchr("\r\n", text.text.back()))
            text.text.pop_back();
        printf("  %d,%d %s %x \"", text.x, text.y,
               text.font == &FreeSansBold9pt7b ? "bold" : text.font ? "italic" : text.size > 1 ? "double" : "small", text.color);
        for (const unsigned char c : text.text)
            if (c < ' ' || c > '~')
                printf("\\x%02x", c);
            else
                putchar(c);
        printf("\"%s%s\n", text.overlaps ? " OVERLAPS" : "", text.cut ? " CUT" : "");
    }
    if (getenv("SHOW"))
        for (int y = 0; y < SCREEN_HEIGHT; ++y, putchar('\n'))
            for (int x = 0; x < SCREEN_WIDTH; ++x)
                putchar(display.pixels[y * SCREEN_WIDTH + x] ? '#' : '.');
}

static PopupResult receive(const std::string &packet)
{
    leftovers();
    return dispWindow(packet.c_str());
}

static PopupResult transmit(unsigned channel, const std::string &name, const std::string &info)
{
    leftovers();
    txDisp event{};
    event.tx_ch = channel;
    strncpy(event.name, name.c_str(), sizeof(event.name));
    strncpy(event.info, info.c_str(), sizeof(event.info) - 1);
    return dispTxWindow(event);
}

// One hash for every symbol table and overlay, with every code.
static void symbols()
{
    std::string tables = "/\\";
    for (char c = '0'; c <= '9'; ++c)
        tables += c;
    for (char c = 'A'; c <= 'Z'; ++c)
        tables += c;
    for (const char table : tables + "a!")
    {
        uint32_t hash = 2166136261u;
        for (char code = '!'; code <= '~'; ++code)
        {
            receive(std::string("N0CALL>APRS:!4903.50N") + table + "07201.75W" + code);
            hash = pixelHash(hash);
        }
        printf("  %c %08x\n", table, unsigned(hash));
    }
}

static void refusals()
{
    const std::string packet = "N0CALL>APRS:!4903.50N/07201.75W-";
    config.rx_display = config.tx_display = false;
    assert(receive(packet) == PopupResult::Skipped && transmit(TXCH_RF, "N0CALL", "x") == PopupResult::Skipped);
    config.rx_display = config.tx_display = true;
    assert(receive("no packet") == PopupResult::Skipped);
#ifdef OLED
    panelReady = false;
    assert(receive(packet) == PopupResult::Deferred && transmit(TXCH_RF, "N0CALL", "x") == PopupResult::Deferred);
    panelReady = true;
    busFree = false;
    assert(receive(packet) == PopupResult::Deferred && transmit(TXCH_RF, "N0CALL", "x") == PopupResult::Deferred);
    assert(!timeHalfSec);
    busFree = true;
#endif
}

int main(int, char **argv)
{
    refusals();
    std::ifstream file(argv[1]);
    assert(file);
    for (std::string line; std::getline(file, line);)
    {
        if (line.empty() || line[0] == '#')
            continue;
        puts(line.c_str());
        double heading;
        if (sscanf(line.c_str(), "@base %lf %lf", &baseLatitude, &baseLongitude) == 2)
            haveBase = true;
        else if (line == "@base none")
            haveBase = false;
        else if (sscanf(line.c_str(), "@limit %u", &config.filterDistant) == 1)
            continue;
        else if (sscanf(line.c_str(), "@eqns %f %f %f", equation, equation + 1, equation + 2) == 3)
            haveEquation = true;
        else if (line == "@eqns none")
            haveEquation = false;
        else if (sscanf(line.c_str(), "@heading %lf", &heading) == 1)
            config.h_up = true, SB_HEADING = heading;
        else if (line == "@heading none")
            config.h_up = false;
        else if (line == "@symbols")
            symbols();
        else if (!line.compare(0, 4, "@tx "))
        {
            const size_t space = line.find(' ', 6);
            report(transmit(line[4] - '0', line.substr(6, space - 6), unescape(line.substr(space + 1))));
        }
        else
            report(receive(unescape(line)));
    }
}
