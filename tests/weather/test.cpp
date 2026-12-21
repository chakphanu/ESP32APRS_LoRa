#include <cassert>
#include <cstring>
#include <cstdio>
#include <parse_aprs.h>

static ParseAPRS parser;
static pbuf_t packet;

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
