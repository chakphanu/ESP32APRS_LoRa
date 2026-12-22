#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "parse_aprs.h"
#include "../../src/display/ui.h"

// Each test thread is one producer.
static thread_local fw::aprs::HistoryWorkspace workspace;

namespace
{
unsigned failures = 0;
constexpr unsigned messageTypes = T_MESSAGE | T_TELEMETRY | T_QUERY;

void check(bool condition, const std::string &label)
{
    if (!condition)
    {
        fprintf(stderr, "Message regression failed: %s\n", label.c_str());
        ++failures;
    }
}

bool matches(const char *ptr, int length, const char *expected)
{
    return length == static_cast<int>(strlen(expected)) &&
        (length == 0 || (ptr && !memcmp(ptr, expected, length)));
}

struct Message
{
    const char *payload;
    const char *body;
    const char *id = "";
    const char *to = "K1ABC-1";
    bool ack = false;
    bool rej = false;
    unsigned type = T_MESSAGE;
    unsigned flags = 0;
};

#include "web_decode.inc"

bool decodeList(pbuf_t &aprs, const pkgListType &pkg, ParseAPRS &aprsParse)
{
    do
    {
#include "web_list_decode.inc"
    } while (false);
    return false;
}

void checkMessage(const Message &c, const pbuf_t &aprs, const std::string &label)
{
    check((aprs.packettype & messageTypes) == c.type &&
        aprs.flags == c.flags &&
        matches(aprs.dstname, aprs.dstname_len, c.to) &&
        matches(aprs.msg.body, aprs.msg.body_len, c.body) &&
        matches(aprs.msg.msgid, aprs.msg.msgid_len, c.id) &&
        bool(aprs.msg.is_ack) == c.ack && bool(aprs.msg.is_rej) == c.rej &&
        (aprs.msg.msgid != nullptr) == (*c.id != '\0') &&
        (aprs.msg.body != nullptr) == (c.type == T_MESSAGE), label);
}

void checkWebRow(const Message &c, const pbuf_t &aprs, const std::string &label)
{
    char buf[220];
    unsigned rows = 0;
    auto row = [&](const char *key, const char *value) {
        ++rows;
        check(key == std::string("to ") + c.to && !strcmp(value, c.body),
            label + " detail row");
    };
#include "web_message.inc"
    check(rows == (c.type == T_MESSAGE ? 1u : 0u), label + " detail row count");
}

struct PopupTextRun
{
    std::string printed;
    int x;
    int y;
    int endX;
    int endY;
};

struct PopupOutput
{
    std::vector<PopupTextRun> runs;
    int width = 0;
    unsigned updates = 0;

    void setCursor(int x, int y)
    {
        runs.push_back({{}, x, y, x, y});
    }
    void print(const char *text)
    {
        auto &run = runs.back();
        run.printed += text;
        // Adafruit_GFX classic font, text size 1, with wrapping enabled.
        for (const char *p = text; *p; ++p)
        {
            if (run.endX + 6 > width)
            {
                run.endX = 0;
                run.endY += 8;
            }
            run.endX += 6;
        }
    }
    void println(const char *text) { print(text); }
    void printf(const char *format, const char *text)
    {
        assert(!strcmp(format, "%s"));
        print(text);
    }
    void fillRect(int, int, int, int, int) {}
    void drawRoundRect(int, int, int, int, int, int) {}
    void fillRoundRect(int, int, int, int, int, int) {}
    void setTextColor(int) {}
    void setFont() {}
    void display() { ++updates; }
};

PopupResult renderPopup(PopupOutput &display, const pbuf_t &aprs, bool allowFlush = true)
{
    constexpr int BLACK = 0;
    constexpr int WHITE = 1;
    auto flushPopup = [&display, allowFlush]() {
        if (!allowFlush)
            return PopupResult::Deferred;
        display.display();
        return PopupResult::Rendered;
    };
    char text[300];
    memset(text, 'X', sizeof(text));
    switch (display.width)
    {
    case 72:
    {
#include "popup_message_0.inc"
    }
    case 128:
    {
#include "popup_message_1.inc"
    }
    case 160:
    {
#include "popup_message_2.inc"
    }
    }
    return PopupResult::Deferred;
}

void checkPopupCopies(const Message &c, const pbuf_t &aprs, const std::string &label)
{
    if (c.type != T_MESSAGE)
        return;
    for (int width : {72, 128, 160})
    {
        PopupOutput display;
        display.width = width;
        const PopupResult result = renderPopup(display, aprs);
        const auto screenLabel = label + " popup " + std::to_string(width);
        if (c.ack || c.rej)
        {
            check(result == PopupResult::Skipped, screenLabel + " skipped");
            check(display.runs.empty() && display.updates == 0, screenLabel + " ack/rej");
            continue;
        }
        check(result == PopupResult::Rendered, screenLabel + " rendered");
        PopupOutput refused;
        refused.width = width;
        check(renderPopup(refused, aprs, false) == PopupResult::Deferred && refused.updates == 0, screenLabel + " refused flush");
        const size_t expectedRuns = width == 72 ? 3 : 4;
        check(display.runs.size() == expectedRuns && display.updates == 1, screenLabel + " text runs");
        if (display.runs.size() != expectedRuns)
            continue;
        const auto &title = display.runs[0];
        const auto &id = display.runs[1];
        const auto &body = display.runs.back();
        check(body.printed == std::string("Msg: ") + c.body &&
            body.x == 2 && body.y == (width == 72 ? 10 : 40), screenLabel + " body");
        if (width == 72)
        {
            check(title.printed == "MESSAGE" && title.x == 10 && title.y == 1 &&
                id.printed == "{" && id.x == 0 && id.y == 10, screenLabel + " header");
            continue;
        }
        const auto &recipient = display.runs[2];
        check(recipient.printed == std::string("To: ") + c.to &&
            recipient.x == 2 && recipient.y == 30, screenLabel + " recipient");
        const int titleX = width == 128 ? 36 : 58;
        const int idX = width == 128 ? 84 : 100;
        check(title.printed == "MESSAGE" && title.x == titleX && title.y == 18 &&
            title.endX <= idX && title.endY == 18 &&
            id.printed == std::string("{") + c.id + "}" && id.x == idX && id.y == 18 &&
            id.endX == idX + 6 * (2 + static_cast<int>(strlen(c.id))) &&
            id.endY == 18 && id.endX <= (width == 128 ? 126 : 158), screenLabel + " header");
    }
}

void checkCase(pbuf_t &aprs, const Message &c, bool wrapped, const char *terminator)
{
    std::string recipient = c.to;
    recipient.resize(9, ' ');
    const std::string raw = std::string(wrapped ? "N0GW>APRS:}W1AW>APRS::" : "W1AW>APRS::") +
        recipient + ":" + c.payload + terminator;
    const std::string literal = recipient + ":" + c.payload + terminator;
    ParseAPRS aprsParse;
    // Retain stale data beyond the current packet to exercise frame reuse.
    for (int mode : {0, 1, 2})
    {
        memcpy(aprs.data, raw.c_str(), raw.size() + 1);
        // Mode 2 has a non-NUL byte from the reused storage after packet_len.
        if (mode == 2)
            aprs.data[raw.size()] = 'X';
        aprs.packet_len = raw.size() + (mode == 1);
        aprs.buf_len = sizeof(aprs.data);
        aprs.srccall_end = strchr(aprs.data, '>');
        aprs.dstcall_end = aprs.dstcall_end_or_ssid = strchr(aprs.data, ':');
        aprs.info_start = aprs.dstcall_end + 1;
        assert(aprsParse.parse_aprs(&aprs));
        checkMessage(c, aprs, raw + " direct");
        check(matches(aprs.comment, aprs.comment_len, literal.c_str()) &&
            !memcmp(aprs.data, raw.c_str(), raw.size()) &&
            aprs.data[raw.size()] == (mode == 2 ? 'X' : '\0'), raw + " literal");
        checkPopupCopies(c, aprs, raw);
    }

    const int idx = pkgListUpdate(workspace, wrapped ? "N0GW" : "W1AW", raw.c_str(),
        pkgType(strchr(raw.c_str(), ':') + 1), true, nullptr);
    assert(idx >= 0);
    pkgListType pkg{};
    char saved[400], src[12], dst[12], path[160];
    assert(snapshotPacket(idx, pkg, saved, sizeof(saved)));
    assert(aprsDecodePkg(pkg, aprs, aprsParse, src, sizeof(src), dst, sizeof(dst), path, sizeof(path)));
    checkMessage(c, aprs, raw + " detail");
    checkWebRow(c, aprs, raw);
    aprs = {};
    assert(snapshotPacket(idx, pkg, aprs.data, sizeof(aprs.data)));
    assert(decodeList(aprs, pkg, aprsParse));
    checkMessage(c, aprs, raw + " list");
    assert(snapshotPacket(idx, pkg, saved, sizeof(saved)));
    check(pkg.length == raw.size() + 1 && !memcmp(saved, raw.c_str(), pkg.length), raw + " history");
}
}

void testMessages()
{
    const Message cases[] = {
        {"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA{A1B2C",
         "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", "A1B2C"},
        {"A", "A"},
        {"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA",
         "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"},
        {"OK", "OK"},
        {"Meet at club", "Meet at club", "", "K1ABC"},
        {"Meet K1ABC-1", "Meet K1ABC-1", "", "HS5TQA-15"},
        {"  Next stop  ", "  Next stop  "},
        {"", ""},
        {"OK{1", "OK", "1"},
        {"OK{123", "OK", "123"},
        {"OK{4512", "OK", "4512"},
        {"OK{65535", "OK", "65535"},
        {"OK{00001", "OK", "00001"},
        {"OK{AB", "OK", "AB"},
        {"OK{A", "OK", "A"},
        {"OK{A1B", "OK", "A1B"},
        {"OK{1a2B", "OK", "1a2B"},
        {"OK{1A2Bc", "OK", "1A2Bc"},
        {"See you{12}34", "See you", "12"},
        {"See you{AB}", "See you", "AB"},
        {"See you{A1}b2", "See you", "A1"},
        {"ack123", "", "123", "K1ABC-1", true},
        {"ackA1B", "", "A1B", "K1ABC-1", true},
        {"ack65535", "", "65535", "K1ABC-1", true},
        {"ack12}34", "", "12", "K1ABC-1", true},
        {"ackAB}", "", "AB", "K1ABC-1", true},
        {"rejA", "", "A", "K1ABC-1", false, true},
        {"rej65535", "", "65535", "K1ABC-1", false, true},
        {"rej12}34", "", "12", "K1ABC-1", false, true},
        {"ack received", "ack received"},
        {"acknowledge", "acknowledge"},
        {"ack 123", "ack 123"},
        {"rej12}3", "rej12}3"},
        {"reject meeting", "reject meeting"},
        {"ack", "ack"},
        {"rej", "rej"},
        {" ack123", " ack123"},
        {"ack123{456", "ack123", "456"},
        {"ack{123", "ack", "123"},
        {"rejA{B", "rejA", "B"},
        {"OK{", "OK{"},
        {"OK{ABCDEF", "OK{ABCDEF"},
        {"OK{A B", "OK{A B"},
        {"OK{AB}C", "OK{AB}C"},
        {"OK{AB}C!", "OK{AB}C!"},
        {"OK{A}BC", "OK{A}BC"},
        {"ackAB}C!", "ackAB}C!"},
        {"BOOT", "BOOT"},
        {"BOOT{65535", "BOOT", "65535"},
        {"PHG5132 /A=001234 |ss11|", "PHG5132 /A=001234 |ss11|"},
        {"?APRSP", "", "", "K1ABC-1", false, false, T_QUERY},
        {"PARM.RxTraffic,Speed", "", "", "K1ABC-1", false, false, T_TELEMETRY, F_PARM},
    };
    pbuf_t aprs{};
    for (bool wrapped : {false, true})
    {
        for (const char *terminator : {"", "\r", "\n", "\r\n"})
            for (const auto &c : cases)
                checkCase(aprs, c, wrapped, terminator);
    }
    assert(!failures);
}
