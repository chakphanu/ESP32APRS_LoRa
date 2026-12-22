#include "format.h"

#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

namespace {

using fw::wx::formatAprs;
using fw::wx::formatJson;

constexpr int64_t epoch = 1700000000;
constexpr char emptyAprs[] = ".../...g...t...r...p...P...h..b.....";
constexpr char emptyJson[] = "{\"timeStamp\":\"1700000000\"}";
constexpr char allAprs[] =
    "180/010g012t068r010p020P024h00b10132l200S042m066M345w065W340v056d025D090"
    "X1234F1234o2345u05n046T3422H999B0412I-0124V1512s002";
constexpr char allJson[] =
    "{\"timeStamp\":\"1700000000\",\"windCourse\":\"180\",\"windSpeed\":\"16.1\","
    "\"windGust\":\"20.0\",\"Temperature\":\"20.25\",\"Rain\":\"2.6\",\"Rain24h\":\"5.1\","
    "\"RainGMT\":\"6.2\",\"Humidity\":\"100.0\",\"Barometric\":\"1013.20\","
    "\"solarRad\":\"1200\",\"Voltage\":\"4.12\",\"Current\":\"-123.600\",\"VSolar\":\"15.12\"}";

WeatherData sample()
{
    WeatherData data{};
    data.timeStamp = 123;
    data.visable = 0xffffffff;
    data.winddirection = 180;
    data.windspeed = 16.1F;
    data.windgust = 20;
    data.temperature = 20.25F;
    data.rain = 2.56F;
    data.rain24hr = 5.1F;
    data.rainmidnight = 6.2F;
    data.humidity = 100;
    data.barometric = 1013.2F;
    data.solar = 1200;
    data.snow = 42;
    data.soil_temp = 18.75F;
    data.soil_moisture = 34.5F;
    data.water_temp = 18.5F;
    data.water_tds = 340;
    data.water_level = 56;
    data.pm25 = 25;
    data.pm100 = 90;
    data.co2 = 12340;
    data.ch2o = 1234;
    data.tvoc = 2345;
    data.uv = 5;
    data.sound = 45.6F;
    data.vbat = 4.123F;
    data.ibat = -0.1236F;
    data.vsolar = 15.12F;
    data.pbat = 99;
    return data;
}

void expect(const WeatherData &data, const char *aprs, const char *json,
            float altitude = 0, int64_t timestamp = epoch)
{
    char output[512];
    unsigned char before[sizeof(data)];
    std::memcpy(before, &data, sizeof(data));
    const size_t aprsLength = formatAprs(data, altitude, output, sizeof(output));
    if (std::strcmp(output, aprs) != 0)
        std::fprintf(stderr, "APRS: expected '%s', got '%s'\n", aprs, output);
    assert(aprsLength == std::strlen(aprs));
    assert(std::strcmp(output, aprs) == 0);
    assert(std::memcmp(before, &data, sizeof(data)) == 0);

    const size_t jsonLength = formatJson(data, altitude, timestamp, output, sizeof(output));
    if (std::strcmp(output, json) != 0)
        std::fprintf(stderr, "JSON: expected '%s', got '%s'\n", json, output);
    assert(jsonLength == std::strlen(json));
    assert(std::strcmp(output, json) == 0);
    assert(std::memcmp(before, &data, sizeof(data)) == 0);
}

void allFields()
{
    auto data = sample();
    expect(data, allAprs, allJson);
    data.visable = 0;
    expect(data, emptyAprs, emptyJson);
    data.visable = 0xfc000000;
    expect(data, emptyAprs, emptyJson);
}

void masks()
{
    const char *const aprs[] = {
        "180/...g...t...r...p...P...h..b.....",
        ".../010g...t...r...p...P...h..b.....",
        emptyAprs,
        ".../...g...t068r...p...P...h..b.....T3422",
        ".../...g...t...r010p...P...h..b.....",
        ".../...g...t...r...p020P...h..b.....",
        ".../...g...t...r...p...P024h..b.....",
        ".../...g...t...r...p...P...h00b.....H999",
        ".../...g...t...r...p...P...h..b10132",
        ".../...g...t...r...p...P...h..b.....l200",
        ".../...g...t...r...p...P...h..b.....S042s002",
        ".../...g...t...r...p...P...h..b.....m066",
        ".../...g...t...r...p...P...h..b.....M345",
        ".../...g...t...r...p...P...h..b.....w065",
        ".../...g...t...r...p...P...h..b.....W340",
        ".../...g...t...r...p...P...h..b.....v056",
        ".../...g...t...r...p...P...h..b.....d025",
        ".../...g...t...r...p...P...h..b.....D090",
        ".../...g...t...r...p...P...h..b.....X1234",
        ".../...g...t...r...p...P...h..b.....F1234",
        ".../...g...t...r...p...P...h..b.....o2345",
        ".../...g...t...r...p...P...h..b.....u05",
        ".../...g...t...r...p...P...h..b.....n046",
        ".../...g...t...r...p...P...h..b.....B0412",
        ".../...g...t...r...p...P...h..b.....I-0124",
        ".../...g...t...r...p...P...h..b.....V1512"
    };
    const char *const json[] = {
        ",\"windCourse\":\"180\"",
        ",\"windSpeed\":\"16.1\"",
        "",
        ",\"Temperature\":\"20.25\"",
        ",\"Rain\":\"2.6\"",
        ",\"Rain24h\":\"5.1\"",
        ",\"RainGMT\":\"6.2\"",
        ",\"Humidity\":\"100.0\"",
        ",\"Barometric\":\"1013.20\"",
        ",\"solarRad\":\"1200\"",
        "", "", "", "", "", "", "", "", "", "", "", "", "",
        ",\"Voltage\":\"4.12\"",
        ",\"Current\":\"-123.600\"",
        ",\"VSolar\":\"15.12\""
    };
    static_assert(std::size(aprs) == 26 && std::size(json) == 26);
    auto data = sample();
    for (uint32_t i = 0; i < 26; ++i)
    {
        data.visable = 1u << i;
        std::string expected = "{\"timeStamp\":\"1700000000\"";
        expected += json[i];
        expected += "}";
        expect(data, aprs[i], expected.c_str());
    }

    data.visable = WX_WIND_SPD | WX_WIND_GUST;
    expect(data, ".../010g012t...r...p...P...h..b.....",
           "{\"timeStamp\":\"1700000000\",\"windSpeed\":\"16.1\",\"windGust\":\"20.0\"}");
}

void cold()
{
    WeatherData data{};
    data.visable = WX_TEMP | WX_RAIN | WX_BARO | WX_SOIL_TEMP | WX_WATER_TEMP | WX_UV;
    data.temperature = data.soil_temp = data.water_temp = -40;
    data.barometric = 1008.25F;
    data.uv = 2;
    const char json[] = "{\"timeStamp\":\"1700000000\",\"Temperature\":\"-40.00\","
                        "\"Rain\":\"0.0\",\"Barometric\":\"1023.32\"}";
    expect(data, ".../...g...t-40r000p...P...h..b10269m-40w-40u02T-2000",
           json, 125.0F);

    data.temperature = data.soil_temp = data.water_temp = -20;
    const char json2[] = "{\"timeStamp\":\"1700000000\",\"Temperature\":\"-20.00\","
                         "\"Rain\":\"0.0\",\"Barometric\":\"1023.32\"}";
    expect(data, ".../...g...t-04r000p...P...h..b10254m-04w-04u02T-200",
           json2, 125.0F);

    // t ends at -99 F, which is -72.8 C.
    data = {};
    data.visable = WX_TEMP | WX_SOIL_TEMP;
    for (const float celsius : {-72.7F, -73.4F, -80.0F})
    {
        data.temperature = data.soil_temp = celsius;
        char text[128];
        assert(formatAprs(data, 0, text, sizeof(text)) && std::strstr(text, "t-99r") && std::strstr(text, "m-99T-"));
    }
}

void rain()
{
    WeatherData data{};
    data.visable = WX_RAIN | WX_RAIN24HR | WX_RAIN_GMT;
    data.rain = 12.7F;
    data.rain24hr = 50.8F;
    data.rainmidnight = 25.4F;
    expect(data, ".../...g...t...r050p200P100h..b.....",
           "{\"timeStamp\":\"1700000000\",\"Rain\":\"12.7\",\"Rain24h\":\"50.8\",\"RainGMT\":\"25.4\"}");
}

void edges()
{
    auto data = sample();
    data.visable = WX_WIND_DIR | WX_LUMINOSITY | WX_CO2 | WX_HUMIDITY;
    data.winddirection = 361;
    data.solar = 999;
    data.co2 = 9999;
    data.humidity = 60.4F;
    expect(data, ".../...g...t...r...p...P...h60b.....L999x9999H604",
           "{\"timeStamp\":\"1700000000\",\"windCourse\":\"361\",\"Humidity\":\"60.4\",\"solarRad\":\"999\"}");
    data.winddirection = 360;
    data.solar = 1000;
    data.co2 = 10000;
    data.humidity = 99.9F;
    expect(data, "360/...g...t...r...p...P...h00b.....l000X1000H999",
           "{\"timeStamp\":\"1700000000\",\"windCourse\":\"360\",\"Humidity\":\"99.9\",\"solarRad\":\"1000\"}");

    data.visable = WX_WIND_DIR;
    data.winddirection = 0;
    expect(data, "360/...g...t...r...p...P...h..b.....", "{\"timeStamp\":\"1700000000\",\"windCourse\":\"0\"}");

    // Three digits hold 9.99 inches of rain and 1999 W/m2.
    data = sample();
    data.visable = WX_RAIN | WX_RAIN24HR | WX_RAIN_GMT | WX_LUMINOSITY;
    data.rain = 253.7F;
    data.rain24hr = 253.9F;
    data.rainmidnight = 300;
    data.solar = 1999;
    expect(data, ".../...g...t...r999p...P...h..b.....l999",
           "{\"timeStamp\":\"1700000000\",\"Rain\":\"253.7\",\"Rain24h\":\"253.9\",\"RainGMT\":\"300.0\",\"solarRad\":\"1999\"}");
    data.visable = WX_LUMINOSITY | WX_WIND_SPD | WX_WIND_GUST;
    data.solar = 2000;
    data.windspeed = 1608;
    data.windgust = std::numeric_limits<float>::quiet_NaN();
    char text[256];
    assert(formatAprs(data, 0, text, sizeof(text)) && !std::strcmp(text, ".../999g...t...r...p...P...h..b....."));
    data.windspeed = 1609;
    assert(formatAprs(data, 0, text, sizeof(text)) && !std::strcmp(text, ".../...g...t...r...p...P...h..b....."));

    data.windspeed = 132.8F; // 82.52 mph
    data.windgust = 133;
    assert(formatAprs(data, 0, text, sizeof(text)) && !std::strncmp(text, ".../083g083", 11));

    // The highest value of each field of our own. One more has no field.
    const struct { uint32_t field; float highest, more; const char *text; } own[] = {
        {WX_SNOW, 999, 1000, "S999s039"}, {WX_SOIL_TEMP, 537, 538, "m999"}, {WX_WATER_TEMP, 537, 538, "w999"},
        {WX_WATER_TDS, 9999, 10000, "W9999"}, {WX_WATER_LEVEL, 999, 1000, "v999"}, {WX_PM25, 999, 1000, "d999"},
        {WX_PM100, 999, 1000, "D999"}, {WX_CO2, 99994, 99995, "X9999"}, {WX_CH2O, 9999, 10000, "F9999"},
        {WX_TVOC, 9999, 10000, "o9999"}, {WX_UV, 99, 100, "u99"}, {WX_SOUND, 999, 1000, "n999"},
    };
    for (const auto &c : own)
        for (const float value : {c.highest, c.more})
        {
            data = {};
            data.visable = c.field;
            data.snow = data.water_tds = data.water_level = data.pm25 = data.pm100 = data.ch2o = data.tvoc = value;
            data.soil_temp = data.water_temp = data.sound = value;
            data.co2 = data.uv = value;
            const std::string field = value == c.highest ? c.text : c.field == WX_SNOW ? "s039" : "";
            assert(formatAprs(data, 0, text, sizeof(text)));
            if (text != emptyAprs + field)
                std::fprintf(stderr, "%f: %s\n", value, text);
            assert(text == emptyAprs + field);
        }
    // Whole numbers are rounded once, and there is no field for one below zero.
    const struct { uint32_t field; float value; const char *text; } whole[] = {
        {WX_PM25, 12.7F, "d013"}, {WX_PM100, 12.4F, "D012"}, {WX_PM25, -0.4F, "d000"}, {WX_PM25, -3, ""}, {WX_SNOW, -3, ""},
        {WX_LUMINOSITY, 999.6F, "l000"}, {WX_LUMINOSITY, 1999.6F, ""}, {WX_WATER_TDS, 999.4F, "W999"}, {WX_WATER_TDS, 999.6F, "W1000"},
        {WX_CO2, 9999.4F, "x9999"}, {WX_CO2, 9999.6F, "X1000"}, {WX_CO2, 12346, "X1235"}, {WX_UV, 5.5F, "u06"},
        {WX_SNOW, 12.8F, "S013s001"}, {WX_TVOC, std::numeric_limits<float>::infinity(), ""},
        {WX_CH2O, std::numeric_limits<float>::quiet_NaN(), ""}, {WX_SOUND, -3, ""}, {WX_SOUND, 0.4F, "n000"},
        {WX_SOIL_MOISTURE, -0.3F, ""}, {WX_SOIL_MOISTURE, 0, "M000"}, {WX_SOIL_MOISTURE, 34.56F, "M346"},
    };
    for (const auto &c : whole)
    {
        data = {};
        data.visable = c.field;
        data.solar = data.snow = data.water_tds = data.pm25 = data.pm100 = data.co2 = data.ch2o = data.tvoc = data.uv = data.sound = data.soil_moisture = c.value;
        assert(formatAprs(data, 0, text, sizeof(text)));
        if (text != emptyAprs + std::string(c.text))
            std::fprintf(stderr, "%f: %s\n", c.value, text);
        assert(text == emptyAprs + std::string(c.text));
    }
    // Pressure and humidity in tenths.
    const struct { float hectopascal, percent; const char *b, *h; } tenths[] = {
        {1013.24F, 55.64F, "b10132", "H556"}, {1013.29F, 55.67F, "b10133", "H557"}, {999.96F, 99.94F, "b10000", "H999"}};
    for (const auto &c : tenths)
        for (const uint32_t temperature : {0, WX_TEMP})
        {
            data = {};
            data.visable = WX_BARO | WX_HUMIDITY | temperature;
            data.barometric = c.hectopascal;
            data.humidity = c.percent;
            data.temperature = 15;
            assert(formatAprs(data, 0, text, sizeof(text)) && std::strstr(text, c.b) && std::strstr(text, c.h));
        }
    const struct { float degrees; const char *aprs, *json; } directions[] = {
        {0.4F, "360/", "\"0\""}, {0.6F, "001/", "\"1\""}, {359.6F, "360/", "\"360\""}, {360.7F, "360/", "\"361\""},
        {361, ".../", "\"361\""}, {-5, ".../", nullptr}};
    for (const auto &c : directions)
    {
        data = {};
        data.visable = WX_WIND_DIR;
        data.winddirection = c.degrees;
        assert(formatAprs(data, 0, text, sizeof(text)) && !std::strncmp(text, c.aprs, 4));
        assert(formatJson(data, 0, epoch, text, sizeof(text)) && bool(std::strstr(text, c.json ? c.json : "Course")) == bool(c.json));
    }

    // A full field of soil moisture stands for 100 percent, as with H.
    data = {};
    data.visable = WX_SOIL_MOISTURE | WX_WATER_TEMP;
    data.water_temp = 14.4F;
    for (const float percent : {99.9F, 99.96F, 100.0F, 120.0F})
    {
        data.soil_moisture = percent;
        assert(formatAprs(data, 0, text, sizeof(text)) && text == emptyAprs + std::string("M999w058"));
    }
    data.soil_moisture = std::numeric_limits<float>::quiet_NaN();
    assert(formatAprs(data, 0, text, sizeof(text)) && text == emptyAprs + std::string("w058"));

    data = {};
    data.visable = WX_TEMP;
    data.temperature = 93.3F;
    assert(formatAprs(data, 0, text, sizeof(text)) && std::strstr(text, "t200") && std::strstr(text, "T9997"));
    data.temperature = 93.4F;
    assert(formatAprs(data, 0, text, sizeof(text)) && std::strstr(text, "t200") && !std::strchr(text, 'T'));

    data = {};
    data.visable = WX_HUMIDITY;
    data.humidity = 0.4F;
    expect(data, ".../...g...t...r...p...P...h01b.....H004", "{\"timeStamp\":\"1700000000\",\"Humidity\":\"0.4\"}");

    data.visable = WX_BARO;
    data.barometric = 1008.25F;
    expect(data, ".../...g...t...r...p...P...h..b10233",
           "{\"timeStamp\":\"1700000000\",\"Barometric\":\"1023.32\"}", 125.0F);
    data.visable |= WX_TEMP;
    data.temperature = 537.0F;
    expect(data, ".../...g...t...r...p...P...h..b10233",
           "{\"timeStamp\":\"1700000000\",\"Temperature\":\"537.00\",\"Barometric\":\"1023.32\"}", 125.0F);

    data.visable = WX_VBAT | WX_IBAT | WX_VSOLAR;
    data.vbat = 150;
    data.ibat = 12.345F; // Has no field in mA, and MQTT has no limit.
    data.vsolar = -5;
    expect(data, ".../...g...t...r...p...P...h..b.....B9999V0000",
           "{\"timeStamp\":\"1700000000\",\"Voltage\":\"150.00\",\"Current\":\"12345.000\",\"VSolar\":\"-5.00\"}");
    data.ibat = -9.999F;
    expect(data, ".../...g...t...r...p...P...h..b.....B9999I-9999V0000",
           "{\"timeStamp\":\"1700000000\",\"Voltage\":\"150.00\",\"Current\":\"-9999.000\",\"VSolar\":\"-5.00\"}");

    const struct { float ampere; const char *field; } currents[] = {
        {9.999F, "I9999"}, {9.9994F, "I9999"}, {9.9996F, ""}, {-9.9996F, ""}, {0.0004F, "I0000"}, {-0.0004F, "I0000"},
        {0.0006F, "I0001"}, {-0.0006F, "I-0001"}, {std::numeric_limits<float>::quiet_NaN(), ""}};
    data.visable = WX_IBAT;
    for (const auto &c : currents)
    {
        data.ibat = c.ampere;
        assert(formatAprs(data, 0, text, sizeof(text)) && text == emptyAprs + std::string(c.field));
    }

    data.visable = WX_VBAT | WX_IBAT | WX_VSOLAR;
    data.vbat = std::numeric_limits<float>::quiet_NaN();
    data.ibat = std::numeric_limits<float>::infinity();
    data.vsolar = -std::numeric_limits<float>::infinity();
    char buf[256];
    assert(formatAprs(data, 0, buf, sizeof(buf)) > 0);
    assert(std::strcmp(buf, ".../...g...t...r...p...P...h..b.....B0000V0000") == 0);

    data.visable = 0;
    expect(data, emptyAprs, "{\"timeStamp\":\"2147483647\"}", 0, INT32_MAX);
    expect(data, emptyAprs, "{\"timeStamp\":\"-2147483648\"}", 0, INT64_C(2147483648));
    expect(data, emptyAprs, "{\"timeStamp\":\"-1\"}", 0, INT64_C(4294967295));
    expect(data, emptyAprs, "{\"timeStamp\":\"0\"}", 0, INT64_C(4294967296));
    expect(data, emptyAprs, "{\"timeStamp\":\"-1\"}", 0, INT64_C(-1));
}

void bounds()
{
    auto data = sample();
    char output[512];
    for (bool json : {false, true})
    {
        const char *const expected = json ? allJson : allAprs;
        const size_t len = std::strlen(expected);
        auto format = [&](char *out, size_t capacity) {
            return json ? formatJson(data, 0, epoch, out, capacity)
                        : formatAprs(data, 0, out, capacity);
        };

        assert(format(nullptr, 0) == 0);
        assert(format(nullptr, 256) == 0);
        for (size_t capacity = 0; capacity <= len + 2; ++capacity)
        {
            std::memset(output, '#', sizeof(output));
            size_t result = format(output + 1, capacity);
            assert(output[0] == '#');
            assert(output[capacity + 1] == '#');
            if (capacity <= len)
            {
                assert(result == 0);
                if (capacity)
                    assert(output[1] == '\0');
            }
            else
            {
                assert(result == len);
                assert(std::strcmp(output + 1, expected) == 0);
            }
        }

        assert(format(output, sizeof(output)) == len);
        data.visable = 0;
        const char *const shorter = json ? emptyJson : emptyAprs;
        assert(format(output, sizeof(output)) == std::strlen(shorter));
        assert(std::strcmp(output, shorter) == 0);
        data.visable = 0xffffffff;
        assert(format(output, len) == 0);
        assert(output[0] == '\0');
        assert(format(output, len + 1) == len);
        assert(std::strcmp(output, expected) == 0);
    }
}

} // namespace

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (std::strcmp(argv[1], "all") == 0)
        allFields();
    else if (std::strcmp(argv[1], "masks") == 0)
        masks();
    else if (std::strcmp(argv[1], "cold") == 0)
    {
        cold();
        rain();
    }
    else if (std::strcmp(argv[1], "edges") == 0)
        edges();
    else if (std::strcmp(argv[1], "bounds") == 0)
        bounds();
    else
        return 2;
    std::printf("weather_format %s PASS\n", argv[1]);
}
