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

static void readFrame(const char *info, size_t length)
{
    // Reuse the decoded report and backing storage across frames.
    packet.buf_len = sizeof(packet.data);
    const char header[] = "W1AW>APRS:";
    packet.packet_len = sizeof(header) - 1 + length;
    assert(packet.packet_len > 0 && packet.packet_len < packet.buf_len);
    memcpy(packet.data, header, sizeof(header) - 1);
    memcpy(packet.data + sizeof(header) - 1, info, length);
    packet.data[packet.packet_len] = '\0';
    packet.srccall_end = strchr(packet.data, '>');
    packet.dstcall_end = packet.dstcall_end_or_ssid = strchr(packet.data, ':');
    packet.info_start = packet.dstcall_end + 1;
    assert(parser.parse_aprs(&packet));
}

static void readFrame(const char *info)
{
    readFrame(info, strlen(info));
}

static void readFields(const char *info)
{
    readFrame(info);
    assert(packet.packettype & T_WX);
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

static void testCompressedPosition()
{
    const auto movementFlags = F_CSRSPD | F_ALT | F_RNG;
    for (const char *wrapper : {"", "}N0CALL>APRS:"})
    {
        for (const char *dti : {"!", "=", "/092345z", "@092345z", ";HOME     *201208z", ")HOME!"})
        {
            char info[128];
            const auto read = [&](const char *cst, char table = '/') {
                snprintf(info, sizeof(info), "%s%s%c5L!!<*e7>%s", wrapper, dti, table, cst);
                readFrame(info);
                const unsigned type = *dti == ';' ? T_OBJECT : *dti == ')' ? T_ITEM : T_POSITION;
                assert((packet.packettype & (T_POSITION | T_OBJECT | T_ITEM | T_WX)) == type);
                assert(packet.flags & F_HASPOS);
                assert(packet.symbol[0] == (table >= 'a' && table <= 'j' ? '0' + table - 'a' : table));
                assert(packet.symbol[1] == '>');
            };
            for (char table : {'/', '\\', 'A', 'Z', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j'})
            {
                read("7P[", table);
                assert((packet.flags & movementFlags) == F_CSRSPD);
                assert(packet.course == 88 && fabs(packet.speed - 67.10168654) < 0.001);
                assert(packet.gps_fix_status);
            }
            read("S]Q");
            assert((packet.flags & movementFlags) == F_ALT);
            assert(packet.gps_fix_status && !packet.course && !packet.speed);
            assert(fabs(packet.altitude - 3049.37771) < 0.05);
            read("{{1");
            assert((packet.flags & movementFlags) == F_ALT);
            assert(!packet.gps_fix_status && fabs(packet.altitude - pow(1.002, 8280) * 0.3048) < 0.05);
            read("S]Q/A=001234");
            assert((packet.flags & movementFlags) == F_ALT && fabs(packet.altitude - 376.1232) < 0.001);
            checkComment("");
            read("{+!");
            assert(!(packet.flags & movementFlags) && packet.radio_range == 6);
            assert(!packet.gps_fix_status && !packet.altitude && !packet.speed && !packet.course);
            read("!!_");
            assert((packet.flags & movementFlags) == F_CSRSPD);
            assert(packet.gps_fix_status && packet.course == 360 && !packet.speed && !packet.radio_range);
            for (const char *empty : {"   ", " !_", "! _", "!! ", "|!_", "!|_", "!!|"})
            {
                read(empty);
                assert(!(packet.flags & movementFlags) && !packet.gps_fix_status);
                assert(!packet.course && !packet.speed && !packet.altitude && !packet.radio_range);
                checkComment("");
            }
        }
    }
}

static void testCompressedWeather()
{
    const auto &wx = packet.wx_report;
    const double wind = (pow(1.08, 47) - 1) * 1.852;
    const double altitude = pow(1.002, 4610) * 0.3048;
    const unsigned windFlags = W_WD | W_WS;
    const unsigned weatherFlags = W_WG | W_TEMP;
    for (const char *wrapper : {"", "}N0CALL>APRS:"})
    {
        for (const char *dti : {"!", "=", "/092345z", "@092345z", ";HOME     *201208z"})
        {
            char info[160];
            const auto read = [&](const char *suffix, bool fix) {
                snprintf(info, sizeof(info), "%s%s/5L!!<*e7_%s", wrapper, dti, suffix);
                readFrame(info);
                const unsigned type = *dti == ';' ? T_OBJECT : T_POSITION;
                assert((packet.packettype & (T_POSITION | T_OBJECT | T_ITEM | T_WX)) == (type | T_WX));
                assert((packet.flags & F_HASPOS) && !(packet.flags & F_CSRSPD));
                assert(packet.gps_fix_status == fix && !packet.course && !packet.speed);
                assert(!strcmp(packet.symbol, "/_"));
            };
            read("7P[g005t077h50b09900wRSW", true);
            assert(wx.flags == (windFlags | weatherFlags | W_HUM | W_BAR));
            assert(wx.wind_dir == 88 && fabs(wx.wind_speed - wind) < 0.001);
            assert(fabs(wx.wind_gust - 8.04672) < 0.001 && wx.temp == 25);
            assert(wx.humidity == 50 && wx.pressure == 990);
            checkComment("wRSW");

            read("7P[g005t077Home|gt11|", true);
            assert(wx.flags == (windFlags | weatherFlags) && wx.temp == 25);
            assert(packet.flags & F_B91TLM);
            assert(packet.telemetry.seq == (('g' - '!') * 91 + ('t' - '!')));
            assert(packet.telemetry.val[0] == 1472);
            checkComment("Home");

            for (const char *suffix : {"7P[c180s003", "7P[s003c180", "7P[180/003"})
            {
                read(suffix, true);
                assert(wx.flags == windFlags && wx.wind_dir == 88 && fabs(wx.wind_speed - wind) < 0.001);
                checkComment(suffix + 3);
            }
            read("7P[g005t077s123", true);
            assert(wx.flags == (windFlags | weatherFlags) && fabs(wx.wind_speed - wind) < 0.001);
            checkComment("s123");
            read("7P[g...t   h..b.....", true);
            assert(wx.flags == windFlags && !wx.temp && !wx.humidity && !wx.pressure);
            checkComment("");
            read("!!?", false);
            assert(wx.flags == windFlags && !wx.wind_dir && !wx.wind_speed && !wx.wind_gust);
            checkComment("");

            read("S]Qg005t077", true);
            assert(wx.flags == weatherFlags && !wx.wind_dir && !wx.wind_speed);
            assert((packet.flags & F_ALT) && fabs(packet.altitude - altitude) < 0.05);
            checkComment("");
            read("{+!g005t077", false);
            assert(wx.flags == weatherFlags && !wx.wind_dir && !wx.wind_speed);
            assert(!(packet.flags & F_ALT) && packet.radio_range == 6 && !packet.altitude);
            checkComment("");
            read("   g005t077", false);
            assert(wx.flags == weatherFlags && !wx.wind_dir && !wx.wind_speed && !packet.radio_range);
            checkComment("");
            read("   ", false);
            assert(!wx.flags && !wx.wind_dir && !wx.wind_speed && !wx.temp);
            checkComment("");
        }
        char info[128];
        const auto read = [&](const char *body) {
            snprintf(info, sizeof(info), "%s%s", wrapper, body);
            readFrame(info);
            assert((packet.flags & F_HASPOS) && !(packet.packettype & T_WX));
        };
        read("!/5L!!<*e7>!!_");
        assert(packet.course == 360 && !packet.speed && packet.gps_fix_status == 1);
        assert(packet.flags & F_CSRSPD);
        read("!/5L!!<*e7>7P[g005t077");
        assert(packet.course == 88 && fabs(packet.speed - wind) < 0.001);
        assert(packet.flags & F_CSRSPD);
        checkComment("g005t077");
        read(")HOME!/5L!!<*e7_7P[g005t077");
        assert(packet.packettype & T_ITEM);
        assert(packet.course == 88 && fabs(packet.speed - wind) < 0.001);
        assert(packet.flags & F_CSRSPD);
        checkComment("g005t077");

        // The wire may include a NUL terminator in the recorded byte count.
        snprintf(info, sizeof(info), "%s!/5L!!<*e7_7P[g005t077", wrapper);
        readFrame(info, strlen(info) + 1);
        assert(wx.flags == (windFlags | weatherFlags) && wx.temp == 25);
        checkComment("");
        const size_t end = strlen(info);
        memcpy(info + end + 1, "h50", 4);
        readFrame(info, end + 4);
        assert(wx.flags == (windFlags | weatherFlags) && !wx.humidity);
        checkComment("");
    }
}

static void testCompressedWeatherExtensions()
{
    const unsigned extensionFlags = F_CSRSPD | F_ALT | F_PHG | F_RNG | F_B91TLM;
    const unsigned windFlags = W_WD | W_WS;
    const unsigned weatherFlags = W_WG | W_TEMP;
    for (const char *wrapper : {"", "}N0CALL>APRS:"})
    {
        for (const char *dti : {"!", "=", "/092345z", "@092345z", ";HOME     *201208z"})
        {
            char info[160];
            const auto read = [&](const char *suffix, unsigned flags, unsigned wxFlags, const char *comment) {
                snprintf(info, sizeof(info), "%s%s/5L!!<*e7_%s", wrapper, dti, suffix);
                readFrame(info);
                assert(packet.packettype & T_WX);
                assert((packet.flags & extensionFlags) == flags && (packet.flags & F_HASPOS));
                assert(packet.wx_report.flags == wxFlags);
                assert(!packet.course && !packet.speed);
                checkComment(comment);
            };
            read("7P[g005t077Home /A=001234|gt11| QTH", F_ALT | F_B91TLM,
                 windFlags | weatherFlags, "Home  QTH");
            assert(fabs(packet.altitude - 376.1232) < 0.001);
            assert(packet.telemetry.seq == 6453 && packet.telemetry.val[0] == 1472);
            read("S]Q/A=001234", F_ALT, 0, "");
            assert(fabs(packet.altitude - 376.1232) < 0.001);
            read("   g005t077RNG0004", F_RNG, weatherFlags, "");
            assert(packet.radio_range == 6);
            read("{+!RNG0050", F_RNG, 0, "");
            assert(packet.radio_range == 80);
            read("7P[PHG5130", F_PHG, windFlags, "");
            assert(!strcmp(packet.phg, "5130"));
            read("7P[g005t077RNG0004 PHG5130", F_PHG, windFlags | weatherFlags, "RNG0004 ");
            assert(!strcmp(packet.phg, "5130"));
            read("7P[g005t077|/A=001234!|", F_B91TLM, windFlags | weatherFlags, "");
            assert(!packet.altitude && packet.telemetry.seq == 1306);
            read("7P[g005t077n045T3850H523|gt11|/A=001234Home", F_ALT | F_B91TLM,
                 windFlags | weatherFlags | W_HUM, "n045Home");
            assert(fabs(packet.altitude - 376.1232) < 0.001);
            read("7P[g005t077s123/A=001234", F_ALT, windFlags | weatherFlags, "s123");
            assert(fabs(packet.altitude - 376.1232) < 0.001);
            assert(fabs(packet.wx_report.wind_speed - 67.10168654) < 0.001);
            read("7P[123/456/A=001234", F_ALT, windFlags, "123/456");
            assert(fabs(packet.altitude - 376.1232) < 0.001);

            // Removing a field must never create another recognized field.
            read("7P[P|gt11|HG5130", F_B91TLM, windFlags, "PHG5130");
            read("7P[/A=00|gt11|1234", F_B91TLM, windFlags, "/A=001234");
            read("7P[|gt/A=00123411|", F_ALT, windFlags, "|gt11|");
            read("7P[|gt11||ss11|", F_B91TLM, windFlags, "|ss11|");
            assert(packet.telemetry.seq == 6453);
        }
        // Other weather forms retain their established comment handling.
        char info[128];
        for (const char *body : {"!4903.50N/07201.75W_220/004g005t077PHG5130/A=001234",
                                 "_c220s004g005t077PHG5130/A=001234"})
        {
            snprintf(info, sizeof(info), "%s%s", wrapper, body);
            readFields(info);
            assert(!(packet.flags & extensionFlags));
            checkComment("PHG5130/A=001234");
        }
    }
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
    testCompressedPosition();
    testCompressedWeather();
    testCompressedWeatherExtensions();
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
