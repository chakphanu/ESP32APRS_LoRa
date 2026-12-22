#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "aprs/history.h"
#include "aprs/symbol.h"
#include "aprs/packet_type.h"
#include "parse_aprs.h"

// Each test thread is one producer.
static thread_local fw::aprs::HistoryWorkspace workspace;

namespace
{
unsigned failures = 0;
constexpr int BLACK = 0;
constexpr int WHITE = 1;
constexpr int ST77XX_BLUE = 2;
const char *directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};

void check(bool condition, const std::string &label)
{
    if (!condition)
    {
        fprintf(stderr, "Weather/symbol regression failed: %s\n", label.c_str());
        ++failures;
    }
}

struct PopupOutput
{
    const uint8_t *bitmap = nullptr;
    int color = -1;
    unsigned bitmapCount = 0;
    std::string overlay;
    std::string text;

    void drawYBitmap(int, int, const uint8_t *image, int, int, int ink)
    {
        bitmap = image;
        color = ink;
        ++bitmapCount;
    }
    void drawChar(int, int, char c, int, int, int) { overlay += c; }
    void setCursor(int, int) {}
    void setFont() {}
    void setTextColor(int) {}
    void printf(const char *format, ...)
    {
        char buf[64];
        va_list ap;
        va_start(ap, format);
        vsnprintf(buf, sizeof(buf), format, ap);
        va_end(ap);
        text += buf;
    }
    void print(const char *s) { text += s; }
    void print(unsigned int n) { printf("%u", n); }
    void print(double n, int decimals) { printf("%.*f", decimals, n); }
};

PopupOutput display;

#include "symbol_ui_helpers.inc"
#include "web_decode.inc"

bool decodeList(pbuf_t &aprs, const pkgListType &pkg, ParseAPRS &aprsParse)
{
    do
    {
#include "web_list_decode.inc"
    } while (false);
    return false;
}

std::string listIcon(const pbuf_t &aprs)
{
    char html[100] = "";
    char temp_html[100];
#include "web_list_icon.inc"
    (void)pkgINET;
    return html;
}

std::string detailIcon(const pbuf_t &aprs)
{
#include "web_detail_icon.inc"
    return iconFile;
}

std::string detailSymbol(const pbuf_t &aprs)
{
    std::string result;
    auto row = [&](const char *key, const char *value) {
        assert(!strcmp(key, "Symbol"));
        result = value;
    };
#include "web_detail_symbol.inc"
    return result;
}

std::string webWeather(const pbuf_t &aprs)
{
    char buf[220];
    std::string result;
    auto row = [&](const char *key, const char *value) {
        assert(!strcmp(key, "Weather") && result.empty());
        result = value;
    };
#include "web_weather.inc"
    return result;
}

std::string popupWeather(const pbuf_t &aprs, int width)
{
    display = {};
    int x = 0;
    if (aprs.packettype & T_WX)
    {
        switch (width)
        {
        case 72:
        {
#include "popup_weather_0.inc"
            break;
        }
        case 128:
        {
#include "popup_weather_1.inc"
            break;
        }
        case 160:
        {
#include "popup_weather_2.inc"
            break;
        }
        }
    }
    return display.text;
}

void popupSymbol(pbuf_t &aprs, const uint8_t *bitmap, char overlay, const std::string &label)
{
    for (bool oled : {true, false})
    {
        char original[sizeof(aprs.symbol)];
        memcpy(original, aprs.symbol, sizeof(original));
        display = {};
        if (oled)
        {
#include "popup_symbol_0.inc"
        }
        else
        {
#include "popup_symbol_1.inc"
        }
        const auto name = label + (oled ? " OLED" : " TFT");
        check(display.bitmapCount == 1 && display.bitmap == bitmap &&
            display.color == (oled ? WHITE : ST77XX_BLUE), name + " bitmap");
        check(display.overlay == (overlay ? std::string(2, overlay) : ""), name + " overlay");
        check(!memcmp(original, aprs.symbol, sizeof(original)), name + " parser state");
        memcpy(aprs.symbol, original, sizeof(original));
    }
}

void checkIcon(pbuf_t &aprs, char table, char code, const std::string &file, const std::string &label)
{
    check(detailSymbol(aprs) == std::string{table, code}, label + " detail symbol");
    check(detailIcon(aprs) == file, label + " detail icon");
    check(listIcon(aprs) == "\"icon\":\"" + file + "\",", label + " list icon");
    const auto &icons = table == '/' ? Icon_TableA : Icon_TableB;
    popupSymbol(aprs, icons[code - '!'], table == '/' || table == '\\' ? 0 : table, label);
}

bool decodeFrame(pbuf_t &aprs, const std::string &raw, bool list)
{
    ParseAPRS aprsParse;
    const int idx = pkgListUpdate(workspace, "N0WX", raw.c_str(), pkgType(strchr(raw.c_str(), ':') + 1), true, nullptr);
    assert(idx >= 0);
    pkgListType pkg{};
    if (list)
    {
        static_cast<AprsResult &>(aprs) = {};
        assert(snapshotPacket(idx, pkg, aprs.data, sizeof(aprs.data)));
        return decodeList(aprs, pkg, aprsParse);
    }
    else
    {
        char saved[400], src[12], dst[12], path[160];
        assert(snapshotPacket(idx, pkg, saved, sizeof(saved)));
        return aprsDecodePkg(pkg, aprs, aprsParse, src, sizeof(src), dst, sizeof(dst), path, sizeof(path));
    }
}

void checkUnparsedSymbol(pbuf_t &aprs, const std::string &raw,
                         const std::string &symbol, const char *file)
{
    check(!decodeFrame(aprs, raw, false), raw + " detail unparsed");
    check(!(aprs.flags & F_HASPOS) && aprs.lat == 0.0 && aprs.lng == 0.0,
        raw + " detail no coordinates");
    check(detailSymbol(aprs) == symbol, raw + " detail symbol");
    check(detailIcon(aprs) == file, raw + " detail icon");

    // Last Heard renders only on successful parse, even with a known symbol.
    check(!decodeFrame(aprs, raw, true), raw + " list skips unparsed frame");
}

void checkNoPosition(pbuf_t &aprs, const std::string &raw, const std::string &symbol, const char *file)
{
    for (bool list : {false, true})
    {
        check(decodeFrame(aprs, raw, list), raw + " is a station without a position");
        check(!(aprs.flags & F_HASPOS) && aprs.lat == 0.0 && aprs.lng == 0.0, raw + " no coordinates");
        check(detailSymbol(aprs) == symbol && detailIcon(aprs) == file, raw + " symbol and icon");
    }
}

void checkWeather(pbuf_t &aprs, const std::string &raw, const std::string &web,
                  const std::string &pressure, const std::string &wind)
{
    assert(decodeFrame(aprs, raw, false));
    check(webWeather(aprs) == web, raw + " Weather row");
    for (int width : {72, 128, 160})
    {
        const auto text = popupWeather(aprs, width);
        const auto label = raw + " popup " + std::to_string(width);
        check(pressure.empty() ? text.find("hPa") == std::string::npos : text.find(pressure) != std::string::npos,
            label + " pressure");
        check(wind.empty() ? text.find("kPh") == std::string::npos : text.find(wind) != std::string::npos,
            label + " wind");
    }
}
}

void testWeatherUI()
{
    pbuf_t aprs{};
    for (bool wrapped : {false, true})
    {
        const std::string source = wrapped ? "K3GW>APRS:}N0WX>APRS:" : "N0WX>APRS:";
        for (const char *dti : {"!", "=", "/201208z", "@201208z", ";HOME     *201208z"})
        {
            for (bool compressed : {false, true})
            {
                const std::string pos = compressed ? "/5L!!<*e7_7P[" : "4903.50N/07201.75W_220/004";
                const auto raw = source + dti + pos + "g005t077h50b09900wRSW";
                const std::string wind = compressed ? "67.1" : "6.4";
                const std::string dir = compressed ? "88" : "220";
                checkWeather(aprs, raw, "temp 25.0C hum 50% baro 990.0mb wind " + wind + "km/h dir " + dir + " ",
                    "990.0hPa", wind + "kPh");
            }
        }
        const auto pos = source + "!4903.50N/07201.75W_";
        checkWeather(aprs, pos + "220/004g005t077h50b09900L045", "temp 25.0C hum 50% baro 990.0mb wind 6.4km/h dir 220 ", "990.0hPa", "6.4kPh");
        checkWeather(aprs, pos + "220/004g005t077h50L045", "temp 25.0C hum 50% wind 6.4km/h dir 220 ", "", "6.4kPh");
        checkWeather(aprs, pos + "220/004g005t-01h00", "temp -18.3C hum 100% wind 6.4km/h dir 220 ", "", "6.4kPh");
        checkWeather(aprs, pos + "220/004g005t077Home|ss11|", "temp 25.0C wind 6.4km/h dir 220 ", "", "6.4kPh");
        checkWeather(aprs, source + "!/5L!!<*e7_7P[g005t077Home|ss11|", "temp 25.0C wind 67.1km/h dir 88 ", "", "67.1kPh");
        checkWeather(aprs, source + "_12201200c180s005g005t077h50b09900", "temp 25.0C hum 50% baro 990.0mb wind 8.0km/h dir 180 ", "990.0hPa", "8.0kPh");
        checkWeather(aprs, pos + "000/000g000t077r010", "temp 25.0C wind 0.0km/h dir 0 rain1h 2.5mm", "", "0.0kPh");
        checkWeather(aprs, pos + ".../...g...t...L045", "", "", "");
        check((aprs.wx_report.flags & (W_PAR | W_BAR | W_WS)) == W_PAR, "luminosity only flags");
        checkWeather(aprs, source + "_12201200L045", "", "", "");
        check((aprs.wx_report.flags & (W_PAR | W_BAR | W_WS)) == W_PAR, "positionless luminosity only flags");
        checkWeather(aprs, source + "!/5L!!<*e7_!![", "wind 0.0km/h dir 0 ", "", "0.0kPh");
        checkWeather(aprs, source + "!/5L!!<*e7_   b10000", "baro 1000.0mb ", "1000.0hPa", "");
        checkWeather(aprs, source + "!4903.50N/07201.75W>Home", "", "", "");

        for (bool list : {false, true})
        {
            for (char table : std::string("/\\0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"))
            {
                for (bool compressed : {false, true})
                {
                    const char transmitted = compressed && table >= '0' && table <= '9' ? table - '0' + 'a' : table;
                    const std::string prefix = compressed ? std::string(1, transmitted) + "5L!!<*e7" :
                        "4903.50N" + std::string(1, transmitted) + "07201.75W";
                    for (char code : {'#', '&', '~'})
                    {
                        const auto raw = source + "!" + prefix + code + (compressed ? "7P[" : "Base");
                        assert(decodeFrame(aprs, raw, list));
                        const std::string filename = std::to_string(int(code)) + (table == '/' ? "-1.png" : "-2.png");
                        checkIcon(aprs, table, code, filename, raw);
                    }
                }
            }
        }
    }

    // The null position is a position that the station does not know.
    checkNoPosition(aprs, "N0WX>APRS:!0000.00N000000.00E#", "0#", "35-2.png");
    checkNoPosition(aprs, "N0WX>APRS:!0000.00NP00000.00E#", "P#", "35-2.png");
    checkNoPosition(aprs, "N0WX>APRS:!0000.00N/00000.00E#", "/#", "35-1.png");
    checkNoPosition(aprs, "N0WX>APRS:!0000.00N\\00000.00E#", "\\#", "35-2.png");
    checkNoPosition(aprs, "N0WX>APRS:!0000.00Na00000.00E#", " #", "dot.png");
    checkNoPosition(aprs, "N0WX>APRS:!0000.00N/00000.00E\x7f", "/\x7f", "dot.png");
    checkUnparsedSymbol(aprs, "N0WX>APRS:!0000.00N", "  ", "dot.png");

    // A missing table/code can occur in reports without position.
    memset(aprs.symbol, 0, sizeof(aprs.symbol));
    check(detailIcon(aprs) == "dot.png" && listIcon(aprs) == "\"icon\":\"dot.png\",", "missing symbol");
    popupSymbol(aprs, Icon_TableB['&' - '!'], 'N', "missing symbol");
    aprs.symbol[0] = 'a';
    aprs.symbol[1] = '#';
    check(detailIcon(aprs) == "dot.png" && listIcon(aprs) == "\"icon\":\"dot.png\",", "invalid table");
    popupSymbol(aprs, Icon_TableB['&' - '!'], 'N', "invalid table");
    for (char table : {'/', '\\'})
    {
        aprs.symbol[0] = table;
        aprs.symbol[1] = 0;
        check(detailIcon(aprs) == "dot.png" && listIcon(aprs) == "\"icon\":\"dot.png\",", "invalid code");
        popupSymbol(aprs, table == '/' ? Icon_TableA[0] : Icon_TableB[0], 0, "invalid code");
    }
    assert(!failures);
}
