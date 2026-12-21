#include <cassert>
#include <cstring>
#include <cstdio>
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

static void runWeather()
{
#ifdef APRS_TRACE_TEST
    testPositionTrace();
#endif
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
