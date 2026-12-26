#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "parse_aprs.h"
#include "stations.h"

// Each test thread is one producer.
static thread_local fw::aprs::HistoryWorkspace workspace;

namespace
{
unsigned failures = 0;
void check(bool condition, const std::string &label)
{
    if (!condition)
    {
        fprintf(stderr, "Weather/symbol regression failed: %s\n", label.c_str());
        ++failures;
    }
}

fw::web::StationWork work;
char text[fw::web::stationDetailCapacity];

int receive(const std::string &raw)
{
    const int idx = pkgListUpdate(workspace, "N0WX", raw.c_str(), pkgType(strchr(raw.c_str(), ':') + 1), true, nullptr);
    assert(idx >= 0);
    return idx;
}

// The value of one key, up to the next one.
std::string part(const std::string &json, const std::string &key, const char *end)
{
    const auto at = json.find("\"" + key + "\":");
    return at == std::string::npos ? "" : json.substr(at + key.size() + 3, json.find(end, at + key.size() + 3) - at - key.size() - 3);
}

std::string detail(const std::string &raw)
{
    assert(work.loadDetail(receive(raw)));
    const size_t measured = fw::web::writeStationDetail(work, {}, nullptr, sizeof(text));
    assert(measured && fw::web::writeStationDetail(work, {}, text, measured + 1) == measured);
    return text;
}

std::string list(const std::string &raw)
{
    return fw::web::writeStation(work, receive(raw), {}, text, fw::web::stationCapacity) ? text : "";
}

void checkSymbol(const std::string &raw, const std::string &symbol, bool position)
{
    for (const auto &json : {detail(raw), list(raw)})
        check(part(json, "symbol", ",\"path\"") == "\"" + symbol + "\"" && part(json, "position", ",") == (position ? "true" : "false"),
              raw + " in " + json);
}

void checkWeather(const std::string &raw, const std::string &expected)
{
    const std::string json = detail(raw);
    std::string found;
    if (const auto start = json.find("\"weather\":["); start != std::string::npos)
        for (const char *at = json.c_str() + start + 11; *at != ']'; at = strchr(at, ']') + 1 + (strchr(at, ']')[1] == ','))
        {
            float value;
            char key[20], item[40];
            assert(sscanf(at, "[%f,\"%19[^\"]", &value, key) == 2);
            snprintf(item, sizeof(item), "%s=%.1f ", key, value);
            found += item;
        }
    check(found == expected, raw + " Weather " + found);
}
}

void testWeatherUI()
{
    for (bool wrapped : {false, true})
    {
        const std::string source = wrapped ? "K3GW>APRS:}N0WX>APRS:" : "N0WX>APRS:";
        const std::string tenth = "humidity=50.0 pressure=990.0 ";
        for (const char *dti : {"!", "=", "/201208z", "@201208z", ";HOME     *201208z"})
        {
            checkWeather(source + dti + "4903.50N/07201.75W_220/004g005t077h50b09900wRSW", "wind_dir=220.0 wind_speed=6.4 wind_gust=8.0 temperature=25.0 " + tenth);
            checkWeather(source + dti + "/5L!!<*e7_7P[g005t077h50b09900wRSW", "wind_dir=88.0 wind_speed=67.1 wind_gust=8.0 temperature=25.0 " + tenth);
        }
        const auto pos = source + "!4903.50N/07201.75W_";
        const std::string wind = "wind_dir=220.0 wind_speed=6.4 wind_gust=8.0 ";
        checkWeather(pos + "220/004g005t077h50b09900L045", wind + "temperature=25.0 " + tenth + "luminosity=45.0 ");
        checkWeather(pos + "220/004g005t077h50L045", wind + "temperature=25.0 humidity=50.0 luminosity=45.0 ");
        checkWeather(pos + "220/004g005t-01h00", wind + "temperature=-18.3 humidity=100.0 ");
        checkWeather(pos + "220/004g005t077Home|ss11|", wind + "temperature=25.0 ");
        checkWeather(source + "_12201200c180s005g005t077h50b09900", "wind_dir=180.0 wind_speed=8.0 wind_gust=8.0 temperature=25.0 " + tenth);
        checkWeather(pos + "000/000g000t077r010", "wind_dir=0.0 wind_speed=0.0 wind_gust=0.0 temperature=25.0 rain=2.5 ");
        checkWeather(pos + ".../...g...t...L045", "luminosity=45.0 ");
        checkWeather(source + "_12201200L045", "luminosity=45.0 ");
        checkWeather(source + "!/5L!!<*e7_!![", "wind_dir=0.0 wind_speed=0.0 ");
        checkWeather(source + "!/5L!!<*e7_   b10000", "pressure=1000.0 ");
        checkWeather(source + "!4903.50N/07201.75W>Home", "");

        for (char table : std::string("/\\0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"))
            for (char code : {'#', '&', '~'})
            {
                const std::string symbol = (table == '\\' ? "\\\\" : std::string(1, table)) + code;
                const char transmitted = table >= '0' && table <= '9' ? table - '0' + 'a' : table;
                checkSymbol(source + "!4903.50N" + table + "07201.75W" + code + "Base", symbol, true);
                checkSymbol(source + "!" + transmitted + "5L!!<*e7" + code + "7P[", symbol, true);
            }
    }

    // The null position is a position that the station does not know.
    checkSymbol("N0WX>APRS:!0000.00N000000.00E#", "0#", false);
    checkSymbol("N0WX>APRS:!0000.00NP00000.00E#", "P#", false);
    checkSymbol("N0WX>APRS:!0000.00N\\00000.00E#", "\\\\#", false);
    checkSymbol("N0WX>APRS:!0000.00Na00000.00E#", "", false);
    checkSymbol("N0WX>APRS:>Status", "/B", false); // the parser gives it one
    // Only the detail shows a packet that cannot be read.
    check(list("N0WX>APRS:!0000.00N").empty() && detail("N0WX>APRS:!0000.00N").find("{\"parsed\":false,") == 0, "unparsed");
    assert(!failures);
}
