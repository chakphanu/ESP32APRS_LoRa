#include <cassert>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <initializer_list>
#ifdef APRS_TRACE_TEST
#include <cstdarg>
#endif
#include <parse_aprs.h>

static ParseAPRS parser;
static pbuf_t packet;

#ifdef APRS_TRACE_TEST
static unsigned debugCount;
static unsigned verboseCount;
static unsigned blankCount;
static char lastDebug[160];
static char lastVerbose[160];

void recordAprsLog(bool verbose, const char *format, ...)
{
    char *text = verbose ? lastVerbose : lastDebug;
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(lastDebug), format, args);
    va_end(args);
    if (verbose)
        ++verboseCount;
    else
        ++debugCount;
    if (!strcmp(text, "\n"))
        ++blankCount;
}

static bool readTraceFrame(const char *info)
{
    debugCount = verboseCount = blankCount = 0;
    lastDebug[0] = lastVerbose[0] = '\0';
    memset(&packet, 0, sizeof(packet));
    packet.buf_len = sizeof(packet.data);
    packet.packet_len = snprintf(packet.data, packet.buf_len, "W1AW>APRS:%s", info);
    packet.srccall_end = strchr(packet.data, '>');
    packet.dstcall_end = packet.dstcall_end_or_ssid = strchr(packet.data, ':');
    packet.info_start = packet.dstcall_end + 1;
    return parser.parse_aprs(&packet);
}

static void testPositionTrace()
{
    assert(readTraceFrame("!4903.50N/07201.75W>Home |ss11|/A=001234 QTH"));
    assert((packet.flags & (F_HASPOS | F_ALT | F_B91TLM)) == (F_HASPOS | F_ALT | F_B91TLM));
    assert(packet.telemetry.seq == 7544 && packet.telemetry.val[0] == 1472);
    assert(packet.comment_len == 9 && !strcmp(packet.comment, "Home  QTH"));
    assert(debugCount == 0);
    assert(verboseCount == 2 && blankCount == 0);
    assert(!strcmp(lastVerbose, "Base-91 telemetry: seq=7544, 1 channel(s)"));

    assert(readTraceFrame("!/5L!!<*e7>7P[|ss11|"));
    assert((packet.flags & (F_HASPOS | F_B91TLM)) == (F_HASPOS | F_B91TLM));
    assert(packet.telemetry.seq == 7544 && packet.telemetry.val[0] == 1472);
    assert(debugCount == 0);
    assert(verboseCount == 2 && blankCount == 0);
    assert(!strcmp(lastVerbose, "Base-91 telemetry: seq=7544, 1 channel(s)"));

    assert(!readTraceFrame("!490X.50N/07201.75W>"));
    assert(debugCount == 1 && blankCount == 0);
    assert(!strcmp(lastDebug, "\tsscanf failed posbuf=490X.50N/07201.75W>"));
    assert(verboseCount == 1);
    puts("Position trace levels passed");
}

static void testWeatherTrace()
{
    assert(readTraceFrame("_12201200c180s005g010t050h60b10132"));
    assert(debugCount == 0 && verboseCount == 2);
    assert(!strcmp(lastVerbose, "Humidity: 60.0\n"));

    assert(readTraceFrame("_12201200c180s005g010t050h60b10132H602"));
    assert(debugCount == 0 && verboseCount == 2);
    assert(!strcmp(lastVerbose, "Humidity2: 60.2\n"));
}
#endif

static void readWeather(const char *fields)
{
    memset(&packet, 0, sizeof(packet));
    packet.buf_len = sizeof(packet.data);
    packet.packet_len = snprintf(packet.data, packet.buf_len,
        "W1AW>APRS:_12201200c180s005g010t050%s", fields);
    assert(packet.packet_len > 0 && packet.packet_len < packet.buf_len);
    packet.srccall_end = strchr(packet.data, '>');
    packet.dstname = packet.srccall_end + 1;
    packet.dstname_len = 4;
    packet.dstcall_end = packet.dstcall_end_or_ssid = strchr(packet.data, ':');
    packet.info_start = packet.dstcall_end + 1;
    assert(parser.parse_aprs(&packet) && (packet.packettype & T_WX));
    assert(packet.wx_report.wind_dir == 180);
}


static void readWindOnly(const char *info, unsigned flags)
{
    memset(&packet, 0, sizeof(packet));
    packet.buf_len = sizeof(packet.data);
    packet.packet_len = snprintf(packet.data, packet.buf_len, "W1AW>APRS:%s", info);
    packet.srccall_end = strchr(packet.data, '>');
    packet.dstcall_end = packet.dstcall_end_or_ssid = strchr(packet.data, ':');
    packet.info_start = packet.dstcall_end + 1;
    assert(parser.parse_aprs(&packet) && (packet.packettype & T_WX));
    assert(packet.wx_report.flags == flags);
    if (flags & W_WD)
        assert(packet.wx_report.wind_dir == 180);
    assert(packet.comment == nullptr && packet.comment_len == 0);
}

static void testWeatherComment()
{
    readWeather("Home|ss11|");
    assert(packet.wx_report.flags == (W_WD | W_WS | W_WG | W_TEMP));
    assert(packet.flags & F_B91TLM);
    assert(packet.telemetry.seq == 7544 && packet.b91_ch == 1);
    assert(packet.telemetry.val[0] == 1472 && !packet.b91_bits);
    assert(packet.comment_len == 12 && !strcmp(packet.comment, "12201200Home"));
}

static void readFields(const char *info)
{
    // Reuse the decoded report and backing storage across frames.
    packet.buf_len = sizeof(packet.data);
    packet.packet_len = snprintf(packet.data, packet.buf_len, "W1AW>APRS:%s", info);
    assert(packet.packet_len > 0 && packet.packet_len < packet.buf_len);
    packet.srccall_end = strchr(packet.data, '>');
    packet.dstcall_end = packet.dstcall_end_or_ssid = strchr(packet.data, ':');
    packet.info_start = packet.dstcall_end + 1;
    assert(parser.parse_aprs(&packet) && (packet.packettype & T_WX));
}

static void checkComment(const char *expected)
{
    assert(packet.comment_len == strlen(expected));
    if (*expected)
        assert(packet.comment && !strcmp(packet.comment, expected));
    else
        assert(!packet.comment);
}

static void testWeatherMeasurements()
{
    const auto &wx = packet.wx_report;
    char info[128];
    for (unsigned mask = 0; mask < 8; ++mask)
    {
        const bool speed = mask & 1, temp = mask & 2, hum = mask & 4;
        const unsigned flags = W_WD | W_WG | (speed ? W_WS : 0) |
            (temp ? W_TEMP : 0) | (hum ? W_HUM : 0);
        for (bool located : {false, true})
        {
            snprintf(info, sizeof(info), "%s%sg005t%sh%s",
                     located ? "!4903.50N/07201.75W_220/" : "_12201200c220s",
                     speed ? "004" : "...", temp ? "077" : "...", hum ? "50" : "..");
            readFields(info);
            assert(wx.flags == flags && wx.wind_dir == 220);
            assert(fabs(wx.wind_gust - 8.04672) < 0.001);
            assert(fabs(wx.wind_speed - (speed ? 6.437376 : 0)) < 0.001);
            assert(wx.temp == (temp ? 25 : 0) && wx.humidity == (hum ? 50 : 0));
            assert(bool(packet.flags & F_HASPOS) == located && !(packet.flags & F_CSRSPD));
            checkComment(located ? "" : "12201200");
        }
    }

    readFields("_12201200c...s   gVVVt...r...p...P...h..b.....W....");
    assert(!wx.flags && !wx.wind_speed && !wx.wind_dir && !wx.temp && !wx.humidity);
    checkComment("12201200");

    readFields("_c000s000g000t032H000L000S000x0000u00");
    assert(wx.flags == (W_WD | W_WS | W_WG | W_TEMP | W_HUM | W_PAR | W_SNOW | W_CO2 | W_UV));
    assert(!wx.wind_dir && !wx.wind_speed && !wx.wind_gust && !wx.temp && !wx.humidity);
    assert(!wx.luminosity && !wx.snow && !wx.co2 && !wx.uv);
    checkComment("");

    readFields("_t-01h00m-01w-02");
    assert(wx.flags == (W_TEMP | W_HUM | W_SOIL_TEMP | W_WATER_TEMP));
    assert(fabs(wx.temp + 18.333333) < 0.001 && wx.humidity == 100);
    assert(fabs(wx.soil_temp + 18.333333) < 0.001 && fabs(wx.water_temp + 18.888889) < 0.001);
    readFields("_H523T3860t000h00");
    assert(wx.flags == (W_TEMP | W_HUM));
    assert(fabs(wx.temp - 25.111111) < 0.001 && fabs(wx.humidity - 52.3) < 0.001);
    readFields("_t000h52n045T-050H523B1250I-0123V1800Home");
    assert(wx.flags == (W_TEMP | W_HUM));
    assert(fabs(wx.temp + 18.333333) < 0.001 && fabs(wx.humidity - 52.3) < 0.001);
    checkComment("n045B1250I-0123V1800Home");
    readFields("_T-1250");
    assert(wx.flags == W_TEMP && fabs(wx.temp + 31.666667) < 0.001);
    checkComment("");

    readFields("_r010p020P030b10132l234S042X1234u05");
    assert(wx.flags == (W_R1H | W_R24H | W_RMN | W_BAR | W_PAR | W_SNOW | W_CO2 | W_UV));
    assert(fabs(wx.rain_1h - 2.54) < 0.001 && fabs(wx.rain_24h - 5.08) < 0.001 &&
           fabs(wx.rain_midnight - 7.62) < 0.001 && fabs(wx.pressure - 1013.2) < 0.001);
    assert(wx.luminosity == 1234 && wx.snow == 42 && wx.co2 == 12340 && wx.uv == 5);
    checkComment("");

    for (const char *fields : {"_W034d025D100F1234o2345Home", "_W0034o025O100F1234o2345Home"})
    {
        readFields(fields);
        assert(wx.flags == (W_WATER_TDS | W_PM25 | W_PM100 | W_CH2O | W_TVOC));
        assert(wx.water_tds == 34 && wx.pm25 == 25 && wx.pm100 == 100 && wx.ch2o == 1234 && wx.tvoc == 2345);
        checkComment("Home");
    }

    readFields("_12201200g005t077Meet t123");
    assert(wx.flags == (W_WG | W_TEMP) && wx.temp == 25);
    checkComment("12201200Meet t123");
    readFields("_c180s005g005t077wRSW|ss11|");
    assert(wx.flags == (W_WD | W_WS | W_WG | W_TEMP) && wx.temp == 25);
    assert(packet.flags & F_B91TLM);
    assert(packet.telemetry.seq == 7544 && packet.b91_ch == 1 && packet.telemetry.val[0] == 1472);
    checkComment("wRSW");
    readFields("_c180s005g005t077s123");
    assert(wx.flags == (W_WD | W_WS | W_WG | W_TEMP) && fabs(wx.wind_speed - 8.04672) < 0.001);
    assert(!(packet.flags & F_B91TLM));
    checkComment("s123");
    readFields("_g005t077Q123h50");
    assert(wx.flags == (W_WG | W_TEMP));
    checkComment("Q123h50");
    readFields("_g005t077h5");
    assert(wx.flags == (W_WG | W_TEMP));
    checkComment("h5");
}

static void testWeatherFieldBoundary()
{
    const auto &wx = packet.wx_report;
    char info[128];
    for (const char *suffix : {"T1000", "H100", "t123", "g123", "r123"})
    {
        snprintf(info, sizeof(info), "!4903.50N/07201.75W_220/004g005t077r...p...P...h52b10100T3850H523%sX1234|ss11|", suffix);
        readFields(info);
        assert(wx.flags == (W_WD | W_WS | W_WG | W_TEMP | W_HUM | W_BAR));
        assert(wx.temp == 25 && fabs(wx.humidity - 52.3) < 0.001);
        assert(fabs(wx.wind_gust - 8.04672) < 0.001 && wx.rain_1h == 0);
        assert(packet.flags & F_B91TLM);
        assert(packet.telemetry.seq == 7544 && packet.b91_ch == 1 && packet.telemetry.val[0] == 1472);
        char comment[32];
        snprintf(comment, sizeof(comment), "%sX1234", suffix);
        checkComment(comment);
    }

    readFields("_12201200c220s004g005t077t123h50|ss11|");
    assert(wx.flags == (W_WD | W_WS | W_WG | W_TEMP) && wx.temp == 25);
    checkComment("12201200t123h50");

    readFields("_t...T3850h..H523");
    assert(wx.flags == (W_TEMP | W_HUM) && wx.temp == 25 && fabs(wx.humidity - 52.3) < 0.001);
    checkComment("");
    readFields("_T....t077H...h50");
    assert(wx.flags == (W_TEMP | W_HUM) && wx.temp == 25 && wx.humidity == 50);
    checkComment("");

    readFields("_o025o2345o123W034");
    assert(wx.flags == (W_PM25 | W_TVOC) && wx.pm25 == 25 && wx.tvoc == 2345);
    checkComment("o123W034");
    readFields("_W...W0034u05");
    assert(!wx.flags);
    checkComment("W0034u05");
    readFields("_n045T3850n046H523|ss11|");
    assert(wx.flags == W_TEMP && wx.temp == 25);
    assert(packet.flags & F_B91TLM);
    checkComment("n045n046H523");
    readFields("_L045l234x0420X1234");
    assert(wx.flags == (W_PAR | W_CO2) && wx.luminosity == 1234 && wx.co2 == 12340);
    checkComment("");
}

static void runWeather()
{
#ifdef APRS_TRACE_TEST
    testPositionTrace();
    testWeatherTrace();
#endif
    testWeatherComment();
    testWeatherMeasurements();
    testWeatherFieldBoundary();
    const auto &wx = packet.wx_report;
    for (unsigned n = 0; n < 100; ++n) {
        readWeather("S123L045");
        assert((wx.flags & W_SNOW) && wx.snow == 123);
        assert((wx.flags & W_PAR) && wx.luminosity == 45);
        readWeather("l023S000");
        assert((wx.flags & W_SNOW) && wx.snow == 0);
        assert((wx.flags & W_PAR) && wx.luminosity == 1023);
        readWeather("h60b10132");
        assert(!(wx.flags & (W_SNOW | W_PAR)));
        assert((wx.flags & W_HUM) && wx.humidity == 60);
        assert(!(wx.flags & W_CO2));
        readWeather("x0420");
        assert((wx.flags & W_CO2) && wx.co2 == 420 && !(wx.flags & W_PAR));
        readWeather("L086X1234");
        assert((wx.flags & W_CO2) && wx.co2 == 12340);
        assert((wx.flags & W_PAR) && wx.luminosity == 86);
        readWeather("x0000l012S012");
        assert((wx.flags & W_CO2) && wx.co2 == 0);
        assert((wx.flags & W_PAR) && wx.luminosity == 1012);
        assert((wx.flags & W_SNOW) && wx.snow == 12);
        readWeather("X9999");
        assert((wx.flags & W_CO2) && wx.co2 == 99990);
        readWeather("x9999");
        assert((wx.flags & W_CO2) && wx.co2 == 9999);
        readWeather("L000");
        assert((wx.flags & W_PAR) && wx.luminosity == 0 && !(wx.flags & W_CO2));
    }
    readWindOnly("_c180", W_WD);
    readWindOnly("_s005", W_WS);
    readWindOnly("_c180s005", W_WD | W_WS);
    puts("Weather field isolation passed");
}
#ifdef ESP_PLATFORM
extern "C" void app_main() { runWeather(); puts("TEST_END"); }
#else
int main() { runWeather(); }
#endif
