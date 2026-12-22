#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "parse_aprs.h"

// Each test thread is one producer.
static thread_local fw::aprs::HistoryWorkspace workspace;

namespace
{
constexpr unsigned extensionFlags = F_CSRSPD | F_PHG | F_RNG | F_ALT | F_B91TLM;
unsigned failures = 0;

void check(bool condition, const std::string &label)
{
    if (!condition)
    {
        fprintf(stderr, "Comment regression failed: %s\n", label.c_str());
        ++failures;
    }
}

std::string line(bool wrapped, const std::string &info)
{
    return (wrapped ? "N0GW>APRS:}K1ABC-1>APRS:" : "K1ABC-1>APRS:") + info;
}

void load(pbuf_t &frame, const std::string &raw)
{
    // Keep the preceding frame: its result, and its data beyond the current NUL.
    assert(raw.size() < sizeof(frame.data));
    memcpy(frame.data, raw.c_str(), raw.size() + 1);
    frame.buf_len = sizeof(frame.data);
    frame.packet_len = raw.size();
    frame.srccall_end = strchr(frame.data, '>');
    frame.dstcall_end = frame.dstcall_end_or_ssid = strchr(frame.data, ':');
    frame.info_start = frame.dstcall_end + 1;
    ParseAPRS parser;
    assert(parser.parse_aprs(&frame));
}

bool commentMatches(const pbuf_t &frame, const char *text)
{
    if (!*text)
        return frame.comment == nullptr && frame.comment_len == 0;
    return frame.comment && frame.comment >= frame.data &&
        frame.comment + frame.comment_len < frame.data + sizeof(frame.data) &&
        frame.comment_len == strlen(text) && !strcmp(frame.comment, text);
}

struct PositionCase
{
    const char *tail;
    const char *comment;
    unsigned flags;
    const char *phg = "";
    unsigned range = 0;
    unsigned course = 0;
    double speed = 0;
    double altitude = 0;
    unsigned seq = 7544;
    unsigned a1 = 1472;
};

void positions(pbuf_t &frame, bool wrapped)
{
    const PositionCase cases[] = {
        {"", "", 0},
        {"PHG5132", "", F_PHG, "5132"},
        {"OK", "OK", 0},
        {"RNG0050", "", F_RNG, "", 80},
        {"PHG5:32", "", F_PHG, "5:32"},
        {"PHG5|1122|", "PHG5", F_B91TLM, "", 0, 0, 0, 0, 1472, 1564},
        {"PHG5132Home", "Home", F_PHG, "5132"},
        {"RNG0050Home", "Home", F_RNG, "", 80},
        {"Club PHG", "Club PHG", 0},
        {"Meet RNG", "Meet RNG", 0},
        {"Net/Club", "Net/Club", 0},
        {"440/435 MHz", "440/435 MHz", 0},
        {"361/036Home", "361/036Home", 0},
        {"360/036Home", "Home", F_CSRSPD, "", 0, 360, 66.672},
        {"Home PHG5132 QTH", "Home  QTH", F_PHG, "5132"},
        {"Home RNG0050 QTH", "Home  QTH", F_RNG, "", 80},
        {"Club PHG at QTH", "Club PHG at QTH", 0},
        {"Meet RNG-HOME", "Meet RNG-HOME", 0},
        {"Home 088/036 QTH", "Home 088/036 QTH", 0},
        {"088/036Home", "Home", F_CSRSPD, "", 0, 88, 66.672},
        {"088/036", "", F_CSRSPD, "", 0, 88, 66.672},
        {"000/000", "", F_CSRSPD},
        {".../...Home", "Home", F_CSRSPD},
        {"VVV/VVVHome", "Home", F_CSRSPD},
        {"   /   Home", "Home", F_CSRSPD},
        {"   /036Home", "Home", F_CSRSPD, "", 0, 0, 66.672},
        {"088/   Home", "Home", F_CSRSPD, "", 0, 88},
        {"088/...Home", "Home", F_CSRSPD, "", 0, 88},
        {".../036Home", "Home", F_CSRSPD, "", 0, 0, 66.672},
        {"088/036Home /A=001234 QTH", "Home  QTH", F_CSRSPD | F_ALT, "", 0, 88, 66.672, 376.1232},
        {"088/036PHG5132Home", "Home", F_CSRSPD | F_PHG, "5132", 0, 88, 66.672},
        {"088/036|ss11|", "", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672},
        {"088/036|g123tJ|", "", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672, 0, 6386, 1565},
        {"088/036g|12tJ|", "g", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672, 0, 1473, 7594},
        {"088/036g1|2tJJ|", "g1", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672, 0, 1630, 3772},
        {"088/036g12|tJJ1|", "g12", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672, 0, 7594, 3747},
        {"088/036|g411| great day", " great day", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672, 0, 6389, 1472},
        {"088/036|ss11| great day", " great day", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672},
        {"088/036|ss11|great day", "great day", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672},
        {"088/036|g411| great", " great", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672, 0, 6389, 1472},
        {"088/036|g411| nice day", " nice day", F_CSRSPD | F_B91TLM, "", 0, 88, 66.672, 0, 6389, 1472},
        {"088/036 great day", " great day", F_CSRSPD, "", 0, 88, 66.672},
        {"088/036great day", "great day", F_CSRSPD, "", 0, 88, 66.672},
        {"Home /A=001234 QTH", "Home  QTH", F_ALT, "", 0, 0, 0, 376.1232},
        {"/A=001234Home", "Home", F_ALT, "", 0, 0, 0, 376.1232},
        {"/A=001234", "", F_ALT, "", 0, 0, 0, 376.1232},
        {"Home/A=001234", "Home", F_ALT, "", 0, 0, 0, 376.1232},
        {"Home /A=-00123 QTH", "Home  QTH", F_ALT, "", 0, 0, 0, -37.4904},
        {"Home/A=QTH", "Home/A=QTH", 0},
        {"PHG5132Home /A=001234 QTH|ss11|", "Home  QTH", F_PHG | F_ALT | F_B91TLM, "5132", 0, 0, 0, 376.1232},
        {"|ss11|", "", F_B91TLM},
        {"Home |ss11|/A=001234 QTH", "Home  QTH", F_ALT | F_B91TLM, "", 0, 0, 0, 376.1232},
        // PHG5132 and RNG0050 are legal base-91 characters inside a block.
        {"|PHG5132!|", "", F_B91TLM, "", 0, 0, 0, 0, 4316, 3478},
        {"|RNG0050!|", "", F_B91TLM, "", 0, 0, 0, 0, 4504, 3473},
        {"|/A=001234!|", "", F_B91TLM, "", 0, 0, 0, 0, 1306, 2563},
        // Tokens cannot be formed by joining text around removed blocks.
        {"PH|ss11|G5132", "PHG5132", F_B91TLM},
        {"RNG0050 PHG5132", "RNG0050 ", F_PHG, "5132"},
        {"", "", 0},
    };
    for (const auto &c : cases)
    {
        const auto raw = line(wrapped, std::string("!4903.50N/07201.75W>") + c.tail);
        load(frame, raw);
        check(!(frame.packettype & T_WX) && (frame.flags & extensionFlags) == c.flags &&
              commentMatches(frame, c.comment) && !strcmp(frame.phg, c.phg) &&
              frame.radio_range == c.range && frame.course == c.course &&
              fabs(frame.speed - c.speed) < 0.001 && fabs(frame.altitude - c.altitude) < 0.001,
              raw);
        if (c.flags & F_B91TLM)
            check(frame.telemetry.seq == c.seq && frame.telemetry.val[0] == c.a1 &&
                  frame.b91_ch >= 1 && !frame.b91_bits && !frame.telemetry.bits_set,
                  raw + " telemetry");
    }
}

void literalAndNamed(pbuf_t &frame, bool wrapped)
{
    for (const char *info : {":K1PHG-1  :Meet at club",
                             ":K1ABC-1  :Meet K1PHG-1 at club",
                             ":K1RNG-1  :RNG0050 PHG5132 /A=001234 |ss11|",
                             ":K1PHG-1  :PARM.RxTraffic,Speed",
                             ":K1RNG-1  :?RNG0050 |ss11|",
                             "?PHG5132 /A=001234 |ss11|",
                             ">PHG5132 /A=001234 Net/Club"})
    {
        auto raw = line(wrapped, info);
        load(frame, raw);
        check(!(frame.flags & extensionFlags) && commentMatches(frame, info + 1) &&
              !memcmp(frame.data, raw.c_str(), raw.size() + 1),
              raw);
        if (*info == ':')
        {
            check(frame.dstname_len == 7 && !memcmp(frame.dstname, info + 1, 7), raw + " name");
            if (frame.packettype & T_MESSAGE)
                check(frame.msg.body && !strcmp(frame.msg.body, info + 11), raw + " body");
            if (frame.flags & F_PARM)
                check(!strcmp(frame.tlm_parm.val[0], "RxTraffic"), raw + " definition");
        }
    }
    load(frame, line(wrapped, ">Home PHG5132 |ss11|"));
    check((frame.flags & extensionFlags) == F_B91TLM &&
          commentMatches(frame, "Home PHG5132 ") && frame.telemetry.val[0] == 1472, "Status telemetry");

    load(frame, line(wrapped, ";PHG HOME *211200z4903.50N/07201.75W>PHG5132|ss11|"));
    check((frame.flags & extensionFlags) == (F_PHG | F_B91TLM) &&
          frame.srcname_len == 8 && !memcmp(frame.srcname, "PHG HOME", 8) &&
          commentMatches(frame, ""), "Object name");
    load(frame, line(wrapped, ")RNG-HOME!4903.50N/07201.75W>RNG0050|ss11|"));
    check((frame.flags & extensionFlags) == (F_RNG | F_B91TLM) &&
          frame.srcname_len == 8 && !memcmp(frame.srcname, "RNG-HOME", 8) &&
          commentMatches(frame, ""), "Item name");
}

void compressed(pbuf_t &frame, bool wrapped)
{
    load(frame, line(wrapped, "!/5L!!<*e7>7P["));
    const double speed = frame.speed;
    assert(frame.course == 88 && speed > 0 && (frame.flags & F_CSRSPD));
    load(frame, line(wrapped, "!/5L!!<*e7>7P[123/456Home"));
    check(frame.course == 88 && frame.speed == speed && commentMatches(frame, "123/456Home"),
          "Compressed movement and text");
    load(frame, line(wrapped, "!/5L!!<*e7>!!1/A=001234"));
    check((frame.flags & F_ALT) && fabs(frame.altitude - 376.1232) < 0.001 &&
          commentMatches(frame, ""), "Compressed altitude compatibility");
    load(frame, line(wrapped, "!/5L!!<*e7>{![RNG0050"));
    check((frame.flags & F_RNG) && frame.radio_range == 80 && commentMatches(frame, ""),
          "Compressed range compatibility");
}

#include "web_decode.inc"

// The list path already keeps its snapshot in the parser's own buffer.
bool decodeList(pbuf_t &aprs, const pkgListType &pkg, ParseAPRS &aprsParse)
{
    do
    {
#include "web_list_decode.inc"
    } while (false);
    return false;
}

void snapshotWeb(bool wrapped)
{
    const std::string position = "!4903.50N/07201.75W>";
    for (const auto &info : {position + "Home /A=001234 QTH|ss11|",
                            position + "OK", position,
                            std::string(":K1PHG-1  :Meet at club")})
    {
        const auto raw = line(wrapped, info);
        int idx = pkgListUpdate(workspace, wrapped ? "N0GW" : "K1ABC-1", raw.c_str(),
                                pkgType(strchr(raw.c_str(), ':') + 1), true, nullptr);
        assert(idx >= 0);
        pbuf_t frame{};
        pkgListType snapshot{};
        char historyRaw[400];
        assert(snapshotPacket(idx, snapshot, historyRaw, sizeof(historyRaw)));
        assert(snapshot.length == raw.size() + 1 && !memcmp(historyRaw, raw.c_str(), snapshot.length));
        ParseAPRS parser;
        char src[12], dst[12], path[160];
        assert(aprsDecodePkg(snapshot, frame, parser, src, sizeof(src), dst, sizeof(dst), path, sizeof(path)));
        const char *comment = info[0] == ':' ? info.c_str() + 1 :
            info == position ? "" : info == position + "OK" ? "OK" : "Home  QTH";
        check(frame.packet_len == static_cast<int>(raw.size()) && commentMatches(frame, comment),
              raw + " detail");
        check(!memcmp(historyRaw, raw.c_str(), snapshot.length), raw + " raw detail");
        frame = {};
        assert(snapshotPacket(idx, snapshot, frame.data, sizeof(frame.data)));
        assert(decodeList(frame, snapshot, parser));
        check(frame.packet_len == static_cast<int>(raw.size()) && commentMatches(frame, comment),
              raw + " list");
        assert(snapshotPacket(idx, snapshot, historyRaw, sizeof(historyRaw)));
        check(!memcmp(historyRaw, raw.c_str(), snapshot.length), raw + " stored history");
    }

    // A full-length frame can exceed the smaller Web parser buffer.
    const std::string raw = "K1ABC-1>APRS,WIDE1-1,WIDE2-1,PATH3,PATH4,PATH5,PATH6:" +
        position + std::string(240, 'X');
    assert(raw.size() > sizeof(pbuf_t::data) - 1);
    int idx = pkgListUpdate(workspace, "K1ABC-1", raw.c_str(), FILTER_POSITION, true, nullptr);
    assert(idx >= 0);
    pkgListType snapshot{};
    pbuf_t frame{};
    char historyRaw[400], src[12], dst[12], path[160];
    ParseAPRS parser;
    assert(snapshotPacket(idx, snapshot, historyRaw, sizeof(historyRaw)));
    assert(aprsDecodePkg(snapshot, frame, parser, src, sizeof(src), dst, sizeof(dst), path, sizeof(path)));
    check(frame.packet_len == 299 && frame.data[299] == 0, "Detail copy limit");
    frame = {};
    assert(snapshotPacket(idx, snapshot, frame.data, sizeof(frame.data)));
    assert(decodeList(frame, snapshot, parser));
    check(frame.packet_len == 299 && frame.data[299] == 0, "List copy limit");
}

template <typename Matches>
void checkWebBoundary(bool wrapped, const char *info, Matches matches, TelemetryType *stored = nullptr)
{
    const auto raw = line(wrapped, info);
    int idx = pkgListUpdate(workspace, wrapped ? "N0GW" : "K1ABC-1", raw.c_str(),
                            pkgType(strchr(raw.c_str(), ':') + 1), true, nullptr);
    assert(idx >= 0);
    pbuf_t frame{};
    pkgListType snapshot{};
    ParseAPRS parser;
    char historyRaw[400], src[12], dst[12], path[160];
    assert(snapshotPacket(idx, snapshot, historyRaw, sizeof(historyRaw)));
    const bool detailOk = aprsDecodePkg(snapshot, frame, parser, src, sizeof(src), dst, sizeof(dst), path, sizeof(path));
    check(detailOk && matches(frame), raw + " detail boundary");
    frame = {};
    assert(snapshotPacket(idx, snapshot, frame.data, sizeof(frame.data)));
    const bool listOk = decodeList(frame, snapshot, parser);
    check(listOk && matches(frame), raw + " list boundary");
    if (detailOk && listOk)
    {
        load(frame, raw);
        check(matches(frame), raw + " direct parser boundary");
    }
    assert(snapshotPacket(idx, snapshot, historyRaw, sizeof(historyRaw), stored));
    check(snapshot.length == raw.size() + 1 && !memcmp(historyRaw, raw.c_str(), snapshot.length),
          raw + " stored boundary");
}

void webBoundaries(bool wrapped)
{
    checkWebBoundary(wrapped, ")BASE!/5L!!<*e7>7P[", [](const pbuf_t &frame) {
        return (frame.packettype & T_ITEM) && (frame.flags & F_HASPOS) &&
            frame.srcname_len == 4 && !memcmp(frame.srcname, "BASE", 4) && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, ")BASE!/5L!!<*e7>7P[X", [](const pbuf_t &frame) {
        return (frame.packettype & T_ITEM) && (frame.flags & F_HASPOS) &&
            frame.srcname_len == 4 && !memcmp(frame.srcname, "BASE", 4) && commentMatches(frame, "X");
    });
    checkWebBoundary(wrapped, ")ABC!/5L!!<*e7>7P[X", [](const pbuf_t &frame) {
        return (frame.packettype & T_ITEM) && (frame.flags & F_HASPOS) &&
            frame.srcname_len == 3 && !memcmp(frame.srcname, "ABC", 3) && commentMatches(frame, "X");
    });
    checkWebBoundary(wrapped, ")ABC!/5L!!<*e7>7P[", [](const pbuf_t &frame) {
        return (frame.packettype & T_ITEM) && (frame.flags & F_HASPOS) &&
            frame.srcname_len == 3 && !memcmp(frame.srcname, "ABC", 3) && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, ";BASE     *211200z/5L!!<*e7>7P[", [](const pbuf_t &frame) {
        return (frame.packettype & T_OBJECT) && (frame.flags & F_HASPOS) &&
            frame.srcname_len == 4 && !memcmp(frame.srcname, "BASE", 4) && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, "_c180", [](const pbuf_t &frame) {
        return (frame.packettype & T_WX) && frame.wx_report.flags == W_WD &&
            frame.wx_report.wind_dir == 180 && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W>088/036|g411| great day", [](const pbuf_t &frame) {
        return !(frame.packettype & T_WX) && (frame.flags & extensionFlags) == (F_CSRSPD | F_B91TLM) &&
            frame.course == 88 && fabs(frame.speed - 66.672) < 0.001 &&
            frame.telemetry.seq == 6389 && frame.telemetry.val[0] == 1472 &&
            frame.b91_ch == 1 && !frame.b91_bits && commentMatches(frame, " great day");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W_.../...g...t077", [](const pbuf_t &frame) {
        return (frame.packettype & T_WX) && frame.wx_report.flags == W_TEMP &&
            fabs(frame.wx_report.temp - 25) < 0.001 && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W_.../...g   t077", [](const pbuf_t &frame) {
        return (frame.packettype & T_WX) && frame.wx_report.flags == W_TEMP &&
            fabs(frame.wx_report.temp - 25) < 0.001 && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W_.../...gVVVt077", [](const pbuf_t &frame) {
        return (frame.packettype & T_WX) && frame.wx_report.flags == W_TEMP &&
            fabs(frame.wx_report.temp - 25) < 0.001 && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W_180/004g010t077|g411|", [](const pbuf_t &frame) {
        return (frame.packettype & T_WX) && frame.wx_report.flags == (W_WD | W_WS | W_WG | W_TEMP) &&
            frame.telemetry.seq == 6389 && frame.telemetry.val[0] == 1472 &&
            (frame.flags & F_B91TLM) && commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W_180/004g010t077", [](const pbuf_t &frame) {
        return (frame.packettype & T_WX) && frame.wx_report.flags == (W_WD | W_WS | W_WG | W_TEMP) &&
            frame.wx_report.wind_dir == 180 && fabs(frame.wx_report.temp - 25) < 0.001 &&
            commentMatches(frame, "");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W_180/004g010t077u05", [](const pbuf_t &frame) {
        return (frame.packettype & T_WX) && frame.wx_report.flags == (W_WD | W_WS | W_WG | W_TEMP | W_UV) &&
            frame.wx_report.uv == 5 && fabs(frame.wx_report.temp - 25) < 0.001 &&
            commentMatches(frame, "");
    });
}

struct WaveCase
{
    const char *tail;
    const char *comment;
    unsigned flags;
    double temp = 0;
    double hs = 0;
    double tz = 0;
    double tc = 0;
    double bat = 0;
    unsigned seq = 0;
    unsigned a1 = 0;
    unsigned channels = 0;
};

void waves(pbuf_t &frame, bool wrapped)
{
    constexpr unsigned all = O_TEMP | O_HS | O_TZ | O_TC | O_BAT;
    const WaveCase cases[] = {
        {"T2500W123Z09C10B420", "", all, 25, 123, 9, 10, 4.2},
        {"T2500", "", O_TEMP, 25},
        {"W123", "", O_HS, 0, 123},
        {"Z09", "", O_TZ, 0, 0, 9},
        {"C10", "", O_TC, 0, 0, 0, 10},
        {"B420", "", O_BAT, 0, 0, 0, 0, 4.2},
        {"T0000W000", "", O_TEMP | O_HS},
        {"Z00C00B000", "", O_TZ | O_TC | O_BAT},
        {"T2500W123Z09C10", "", all & ~O_BAT, 25, 123, 9, 10},
        {"B360C10W123T2500Z09", "", all, 25, 123, 9, 10, 3.6},
        {"T1W2Z3C4B5", "", all, 0.01, 2, 3, 4, 0.05},
        {"T2500 Qth", " Qth", O_TEMP, 25},
        {"T2500Home", "Home", O_TEMP, 25},
        {"T2500W123QTH", "QTH", O_TEMP | O_HS, 25, 123},
        {"T2500 Tower Waves Zone Crest Battery", " Tower Waves Zone Crest Battery", O_TEMP, 25},
        {"Tower Waves Zone Crest Battery", "Tower Waves Zone Crest Battery", 0},
        {"TNC2 W1AW ZONE C3PO B2B 1W AXW123", "TNC2 W1AW ZONE C3PO B2B 1W AXW123", 0},
        {"Home W123 QTH B420", "Home  QTH ", O_HS | O_BAT, 0, 123, 0, 0, 4.2},
        {"T2500|ss11|", "", O_TEMP, 25, 0, 0, 0, 0, 7544, 1472, 1},
        {"|T2500W12|Z09C10", "", O_TZ | O_TC, 0, 0, 9, 10, 0, 4658, 1835, 3},
        {"|Z09C10B420|T2500", "", O_TEMP, 25, 0, 0, 0, 0, 5202, 2218, 4},
        {"T2500 |T2500W12| Tower", "  Tower", O_TEMP, 25, 0, 0, 0, 0, 4658, 1835, 3},
        {"QTH|T2500/SEA|ss11|", "QTH|/SEA", O_TEMP, 25, 0, 0, 0, 0, 7544, 1472, 1},
        {"QTH|T2500/SEA|", "QTH|/SEA|", O_TEMP, 25},
        {"|ss11||T2500W12|Z09C10", "|T2500W12|", O_TZ | O_TC, 0, 0, 9, 10, 0, 7544, 1472, 1},
        {"|ab/1|T2500", "", O_TEMP, 25, 0, 0, 0, 0, 5889, 1290, 1},
        {"|ab/1| T2500", " ", O_TEMP, 25, 0, 0, 0, 0, 5889, 1290, 1},
        {"|ab/1|T0", "", O_TEMP, 0, 0, 0, 0, 0, 5889, 1290, 1},
        {"Z09/C10", "/", O_TZ | O_TC, 0, 0, 9, 10},
        {"T2500 T2600", " T2600", O_TEMP, 25},
        {"T-10 B", "T-10 B", 0},
        {"T1234W1234Z123C123B123", "", all, 12.34, 1234, 123, 123, 1.23},
        {"T0", "", O_TEMP},
    };
    for (const char *position : {"!4903.50N\\07201.75WN", "!\\5L!!<*e7N7P["})
    {
        for (const auto &c : cases)
        {
            const std::string info = std::string(position) + c.tail;
            const std::string raw = line(wrapped, info);
            const auto matches = [&c](const pbuf_t &parsed) {
                const auto &v = parsed.wave_report;
                return (parsed.packettype & T_WAVE) && (parsed.flags & F_HASPOS) &&
                    v.flags == c.flags && fabs(v.Temp - c.temp) < 0.001 &&
                    v.Hs == c.hs && v.Tz == c.tz && v.Tc == c.tc &&
                    fabs(v.Bat - c.bat) < 0.001 && commentMatches(parsed, c.comment) &&
                    bool(parsed.flags & F_B91TLM) == bool(c.channels) &&
                    parsed.b91_ch == c.channels && parsed.telemetry.seq == c.seq &&
                    parsed.telemetry.val[0] == c.a1;
            };
            load(frame, raw);
            check(matches(frame), raw + " reused wave frame");
            TelemetryType overlay{};
            overlay.seq = 99;
            overlay.ch_mask = 1;
            overlay.VAL[0] = 123;
            check(overlayTelemetry(overlay, raw.c_str(), raw.size(), frame) == bool(c.channels) &&
                  overlay.seq == c.seq && overlay.VAL[0] == c.a1 &&
                  overlay.ch_mask == (1u << c.channels) - 1, raw + " telemetry overlay");
            TelemetryType stored{};
            checkWebBoundary(wrapped, info.c_str(), matches, &stored);
            check(bool(stored.owner.callsign[0]) == bool(c.channels) &&
                  stored.seq == c.seq && stored.VAL[0] == c.a1 &&
                  stored.ch_mask == (1u << c.channels) - 1, raw + " stored telemetry");
        }

        // Keep the old position-only classification for very short notes.
        for (const char *tail : {"", "T", "OK"})
        {
            const auto info = std::string(position) + tail;
            load(frame, line(wrapped, info));
            check(!(frame.packettype & T_WAVE) && (frame.flags & F_HASPOS) &&
                  frame.wave_report.flags == 0 && commentMatches(frame, tail), info);
        }
    }

    // Keep ordinary position extensions when there is no wave field after
    // the initial Base91 block containing a slash at the course separator.
    const auto positionTelemetry = [](const pbuf_t &parsed) {
        return !(parsed.packettype & (T_WX | T_WAVE)) && (parsed.flags & F_HASPOS) &&
            (parsed.flags & F_B91TLM) && !parsed.wave_report.flags &&
            parsed.telemetry.seq == 5889 && parsed.telemetry.val[0] == 1290 && parsed.b91_ch == 1;
    };
    for (const char *position : {"!4903.50N\\07201.75WN", "!4903.50N/07201.75W>"})
    {
        const auto checkTail = [&](const char *tail, auto matches) {
            const auto info = std::string(position) + tail;
            checkWebBoundary(wrapped, info.c_str(), matches);
        };
        checkTail("|ab/1|/A=001234", [&](const pbuf_t &parsed) {
            return positionTelemetry(parsed) && (parsed.flags & F_ALT) &&
                fabs(parsed.altitude - 376.1232) < 0.001 && commentMatches(parsed, "");
        });
        checkTail("|ab/1|PHG5132", [&](const pbuf_t &parsed) {
            return positionTelemetry(parsed) && (parsed.flags & F_PHG) &&
                !strcmp(parsed.phg, "5132") && commentMatches(parsed, "");
        });
        checkTail("|ab/1|RNG0050", [&](const pbuf_t &parsed) {
            return positionTelemetry(parsed) && (parsed.flags & F_RNG) &&
                parsed.radio_range == 80 && commentMatches(parsed, "");
        });
        checkTail("|ab/1|", [&](const pbuf_t &parsed) {
            return positionTelemetry(parsed) && commentMatches(parsed, "");
        });
        checkTail("|ab/1|W1AW", [&](const pbuf_t &parsed) {
            return positionTelemetry(parsed) && commentMatches(parsed, "W1AW");
        });
        checkTail("088/036|ab/1|T2500", [&](const pbuf_t &parsed) {
            return positionTelemetry(parsed) && (parsed.flags & F_CSRSPD) &&
                parsed.course == 88 && fabs(parsed.speed - 66.672) < 0.001 && commentMatches(parsed, "T2500");
        });
        checkTail("088/036", [](const pbuf_t &parsed) {
            return !(parsed.packettype & (T_WX | T_WAVE)) && (parsed.flags & F_CSRSPD) &&
                parsed.course == 88 && fabs(parsed.speed - 66.672) < 0.001 && commentMatches(parsed, "");
        });
        for (const char *tail : {".../...", "VVV/VVV", "000/000"})
            checkTail(tail, [](const pbuf_t &parsed) {
                return !(parsed.packettype & (T_WX | T_WAVE)) && (parsed.flags & F_CSRSPD) &&
                    !parsed.course && !parsed.speed && commentMatches(parsed, "");
            });
        for (const char *tail : {"180/004g010t077", "c180s004g010t077"})
            checkWebBoundary(wrapped, (std::string("!4903.50N/07201.75W_") + tail).c_str(), [](const pbuf_t &parsed) {
                return !(parsed.packettype & T_WAVE) && (parsed.packettype & T_WX) &&
                    parsed.wx_report.flags == (W_WD | W_WS | W_WG | W_TEMP) &&
                    parsed.wx_report.wind_dir == 180 && fabs(parsed.wx_report.temp - 25) < 0.001 &&
                    commentMatches(parsed, "");
            });
    }
    checkWebBoundary(wrapped, "!4903.50N/07201.75W>|ab/1|T2500", [&](const pbuf_t &parsed) {
        return positionTelemetry(parsed) && commentMatches(parsed, "T2500");
    });
    checkWebBoundary(wrapped, "!4903.50N/07201.75W>Z09/C10", [](const pbuf_t &parsed) {
        return !(parsed.packettype & (T_WX | T_WAVE)) && !parsed.wave_report.flags &&
            commentMatches(parsed, "Z09/C10");
    });
}

} // namespace

void testComments()
{
    pbuf_t frame{};
    for (bool wrapped : {false, true})
    {
        positions(frame, wrapped);
        literalAndNamed(frame, wrapped);
        compressed(frame, wrapped);
        snapshotWeb(wrapped);
        webBoundaries(wrapped);
        waves(frame, wrapped);
    }
    assert(!failures);
}
