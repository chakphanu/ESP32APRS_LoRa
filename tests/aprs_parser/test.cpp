// Prints every field that the APRS parser reports for a fixed set of packets,
// and one digest per packet family for truncated and randomly changed packets.
// run.sh compares the output with expected.txt.
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include "parse_aprs.h"
#ifdef __SANITIZE_ADDRESS__
#include <sanitizer/asan_interface.h>
#else
#define ASAN_POISON_MEMORY_REGION(start, size) ((void)(start), (void)(size))
#define ASAN_UNPOISON_MEMORY_REGION(start, size) ((void)(start), (void)(size))
#endif

namespace {

std::string output;

void put(const char *format, ...)
{
    char text[1400];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    output += text;
}

std::string escaped(const char *text, size_t length)
{
    std::string result;
    for (size_t i = 0; i < length; ++i)
    {
        const unsigned char c = text[i];
        char hex[5];
        if (c == '\\')
            result += "\\\\";
        else if (c >= 0x20 && c <= 0x7e)
            result += char(c);
        else
        {
            snprintf(hex, sizeof(hex), "\\x%02x", c);
            result += hex;
        }
    }
    return result;
}

std::string unescaped(const std::string &line)
{
    std::string result;
    for (size_t i = 0; i < line.size(); ++i)
    {
        if (line[i] != '\\')
            result += line[i];
        else if (line[i + 1] == 'x')
        {
            result += char(std::stoi(line.substr(i + 2, 2), nullptr, 16));
            i += 3;
        }
        else
            result += line[++i];
    }
    return result;
}

// Load a line the way the station history does.
bool load(pbuf_t &frame, const std::string &raw)
{
    frame.buf_len = sizeof(frame.data);
    frame.packet_len = raw.size();
    memcpy(frame.data, raw.data(), raw.size());
    frame.data[raw.size()] = '\0';
    const char *gt = strchr(frame.data, '>');
    const char *colon = strchr(frame.data, ':');
    if (!gt || !colon || gt == frame.data || colon <= gt + 1)
        return false;
    const char *comma = strchr(frame.data, ',');
    const char *end = comma && comma > gt && comma < colon ? comma : colon;
    const char *dash = strchr(gt, '-');
    frame.srccall_end = gt;
    frame.dstcall_end = end;
    frame.dstcall_end_or_ssid = dash && dash <= end ? dash : end;
    frame.dstname = gt + 1;
    frame.dstname_len = end - gt;
    frame.info_start = colon + 1;
    return true;
}

void checkNmeaFix()
{
    pbuf_t frame{};
    for (const std::string prefix : {"W1AW-9>APRS:", "GATE>APRS:}W1AW-9>APRS:"})
    {
        const auto check = [&](const char *sentence, bool valid) {
            for (const int includeNul : {0, 1})
            {
                assert(load(frame, prefix + sentence));
                frame.packet_len += includeNul;
                assert(ParseAPRS::parse_aprs(&frame));
                assert(frame.packettype & T_POSITION);
                assert(frame.symbol[0] == '/' && frame.symbol[1] == '>');
                assert(bool(frame.flags & F_HASPOS) == valid);
                if (valid)
                    assert(frame.lat == 49 && frame.lng == -72);
                else
                    assert(frame.lat == 0 && frame.lng == 0);
            }
        };
        check("$GPGGA,102705,4900.00,N,07200.00,W,1,04,2.0,75.7,M,47.6,M,,", true);
        check("$GPGGA,102705,4900.00,N,07200.00,W,,04,2.0,75.7,M,47.6,M,,", false);
        check("$GPGGA,102705,4900.00,N,07200.00,W", false);
        check("$GPGGA,102705,4900.00,N,07200.00,W,X,04", false);
        check("$GPGGA,102705,4900.00,N,07200.00,W,00,04", false);
        check("$GPGGA,102705,4900.00,N,07200.00,W,0,04", false);
        check("$GPGGA,102705,4900.00,N,07200.00,W,4,04", true);
        check("$GPGLL,4900.00,N,07200.00,W,102705,V\r\n", false);
        check("$GPGLL,4900.00,N,07200.00,W,102705,", false);
        check("$GPGLL,4900.00,N,07200.00,W,102705,A\r\n", true);
        check("$GPGLL,4900.00,N,07200.00,W", true);
    }
}

void checkTelemetryFloatRange()
{
    pbuf_t frame{};
    const std::string tooLarge = "1000000000000000000000000000000000000000";
    assert(load(frame, "N0CALL>APRS:T#003," + tooLarge + ",-" + tooLarge + ",12.5,-4,0,10101010"));
    assert(ParseAPRS::parse_aprs(&frame));
    assert(frame.flags & F_TLM);
    assert(frame.telemetry.valid == 0x1c);
    assert(frame.telemetry.val[0] == 0 && frame.telemetry.val[1] == 0);
    assert(frame.telemetry.val[2] == 12.5F && frame.telemetry.val[3] == -4);
    assert(frame.telemetry.bits_set && frame.telemetry.bits == 0xaa);

    assert(load(frame, "N0CALL>APRS::N0CALL   :EQNS.1e39,-1e39,1e1000,1e-5,-2,3"));
    assert(ParseAPRS::parse_aprs(&frame));
    assert(frame.flags & F_EQNS);
    assert(frame.tlm_eqns.val[0] == 0 && frame.tlm_eqns.val[1] == 0 && frame.tlm_eqns.val[2] == 0);
    assert(frame.tlm_eqns.val[3] == 1e-5F && frame.tlm_eqns.val[4] == -2 && frame.tlm_eqns.val[5] == 3);
}

void number(const char *name, double value)
{
    if (std::isnan(value))
        put(" %s=nan", name);
    else if (value != 0)
        put(" %s=%.6g", name, value);
}

void text(const char *name, const pbuf_t &frame, const char *start, int length)
{
    if (!start && !length)
        return;
    if (!start)
        put(" %s=NULL+%d", name, length);
    else
        put(" %s=@%d+%d\"%s\"", name, int(start - frame.data), length,
            escaped(start, length < 0 ? 0 : length).c_str());
}

void fixedText(const char *name, const char *start, size_t length)
{
    while (length && !start[length - 1])
        --length;
    if (length)
        put(" %s=\"%s\"", name, escaped(start, length).c_str());
}

// Only fields that differ from zero are printed.
void report(const pbuf_t &frame, const pbuf_t &before, int result)
{
    put(" result=%d type=%x flags=%x", result, frame.packettype, frame.flags);
    if (frame.refusal)
        put(" refusal=\"%s\"", frame.refusal);
    fixedText("symbol", frame.symbol, sizeof(frame.symbol));
    number("lat", frame.lat);
    number("lng", frame.lng);
    number("ambiguity", frame.pos_ambiguity);
    number("resolution", frame.pos_resolution);
    number("fix", frame.gps_fix_status);
    number("range", frame.radio_range);
    number("altitude", frame.altitude);
    number("course", frame.course);
    number("speed", frame.speed);
    fixedText("phg", frame.phg, sizeof(frame.phg));
    text("name", frame, frame.srcname, frame.srcname_len);
    text("comment", frame, frame.comment, frame.comment_len);

    // The header pointers move only for a third-party packet and a message.
    if (frame.info_start != before.info_start || frame.srccall_end != before.srccall_end ||
        frame.dstcall_end != before.dstcall_end ||
        frame.dstcall_end_or_ssid != before.dstcall_end_or_ssid)
        put(" header=%d,%d,%d,%d", int(frame.srccall_end - frame.data),
            int(frame.dstcall_end_or_ssid - frame.data), int(frame.dstcall_end - frame.data),
            int(frame.info_start - frame.data));
    if (frame.dstname != before.dstname || frame.dstname_len != before.dstname_len)
        text("to", frame, frame.dstname, frame.dstname_len);

    const auto &msg = frame.msg;
    text("body", frame, msg.body, msg.body_len);
    text("id", frame, msg.msgid, msg.msgid_len);
    number("ack", msg.is_ack);
    number("rej", msg.is_rej);

    const auto &tlm = frame.telemetry;
    number("seq", tlm.seq);
    for (int i = 0; i < 5; ++i)
        number(("a" + std::to_string(i + 1)).c_str(), tlm.val[i]);
    number("valid", tlm.valid);
    number("bits", tlm.bits);
    number("bits_set", tlm.bits_set);
    number("sense", tlm.bitsFlag);
    number("b91_ch", frame.b91_ch);
    number("b91_bits", frame.b91_bits);
    fixedText("parm", frame.tlm_parm.val[0], sizeof(frame.tlm_parm.val));
    fixedText("unit", frame.tlm_unit.val[0], sizeof(frame.tlm_unit.val));
    for (int i = 0; i < 15; ++i)
        number(("eqn" + std::to_string(i)).c_str(), frame.tlm_eqns.val[i]);

    const auto &wx = frame.wx_report;
    if (wx.flags)
        put(" wx=%x", wx.flags);
    number("wind_dir", wx.wind_dir);
    number("wind_speed", wx.wind_speed);
    number("gust", wx.wind_gust);
    number("temp", wx.temp);
    number("rain_1h", wx.rain_1h);
    number("rain_24h", wx.rain_24h);
    number("rain_mn", wx.rain_midnight);
    number("humidity", wx.humidity);
    number("pressure", wx.pressure);
    number("light", wx.luminosity);
    number("uv", wx.uv);
    number("snow", wx.snow);
    number("soil_temp", wx.soil_temp);
    number("soil_moisture", wx.soil_moisture);
    number("water_temp", wx.water_temp);
    number("water_tds", wx.water_tds);
    number("water_level", wx.water_level);
    number("pm25", wx.pm25);
    number("pm100", wx.pm100);
    number("co2", wx.co2);
    number("ch2o", wx.ch2o);
    number("tvoc", wx.tvoc);

    const auto &wave = frame.wave_report;
    if (wave.flags)
        put(" wave=%x", wave.flags);
    number("wave_temp", wave.Temp);
    number("hs", wave.Hs);
    number("tz", wave.Tz);
    number("tc", wave.Tc);
    number("bat", wave.Bat);

    // The parser joins the comment in place. It may not touch other bytes.
    if (frame.comment && frame.comment[frame.comment_len])
        put(" UNTERMINATED-COMMENT");
    if (memcmp(frame.data, before.data, sizeof(frame.data)))
        put(" data=\"%s\"", escaped(frame.data, frame.packet_len + 1).c_str());
    const size_t used = frame.packet_len + 1;
    if (memcmp(frame.data + used, before.data + used, sizeof(frame.data) - used) ||
        frame.packet_len != before.packet_len || frame.buf_len != before.buf_len)
        put(" CHANGED-INPUT");
    put("\n");
}

void parse(const std::string &raw)
{
    // Separate heap blocks let ASan see an access outside the result.
    auto frame = std::make_unique<pbuf_t>();
    memset(frame.get(), 0, sizeof(*frame));
    if (!load(*frame, raw))
    {
        put(" no header\n");
        return;
    }
    const auto before = std::make_unique<pbuf_t>(*frame);
    // The bytes after the terminator belong to an earlier, longer packet.
    char *stale = frame->data + raw.size() + 1;
    const size_t staleSize = reinterpret_cast<char *>(frame.get() + 1) - stale;
    ASAN_POISON_MEMORY_REGION(stale, staleSize);
    const int result = ParseAPRS::parse_aprs(frame.get());
    ASAN_UNPOISON_MEMORY_REGION(stale, staleSize);
    const size_t start = output.size();
    report(*frame, *before, result);

    // The same packet after all earlier ones in one pbuf_t reports the same.
    static pbuf_t reused;
    load(reused, raw);
    const pbuf_t loaded = reused;
    const int again = ParseAPRS::parse_aprs(&reused);
    const std::string fresh = output.substr(start);
    output.resize(start);
    report(reused, loaded, again);
    if (output.substr(start) != fresh)
        put(" DEPENDS ON THE EARLIER PACKET, fresh:\n%s", fresh.c_str());
}

struct Random
{
    uint64_t state;
    unsigned below(unsigned limit)
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return unsigned((state >> 20) % limit);
    }
};

struct Digest
{
    uint64_t value = 14695981039346656037u;
    unsigned count = 0;
    void add(const std::string &text)
    {
        for (unsigned char c : text)
            value = (value ^ c) * 1099511628211u;
        ++count;
    }
};

struct Family
{
    std::string title;
    std::vector<std::string> packets;
};

constexpr size_t longest = sizeof(pbuf_t::data) - 1;

std::string changed(const std::vector<std::string> &all, const std::string &raw, Random &random)
{
    static const char common[] = "0123456789 ./\\|!,:;>_*{}#$ABCNSEWTPRZgtrhbcs-+\x7f\x80\xff\x01";
    std::string result = raw;
    for (unsigned n = 1 + random.below(4); n; --n)
    {
        const size_t at = random.below(result.size() + 1);
        const char c = random.below(4) ? common[random.below(sizeof(common) - 1)] : char(random.below(255) + 1);
        const auto &other = all[random.below(all.size())];
        switch (random.below(6))
        {
        case 0: if (at < result.size()) result[at] = c; break;
        case 1: result.insert(at, 1, c); break;
        case 2: result.erase(at, 1 + random.below(8)); break;
        case 3: result.resize(at); break;
        case 4: result += other.substr(random.below(other.size())); break;
        case 5: result.insert(at, other.substr(random.below(other.size()), 1 + random.below(40))); break;
        }
    }
    if (result.size() > longest)
        result.resize(longest);
    return result;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    checkNmeaFix();
    checkTelemetryFloatRange();
    std::vector<Family> families;
    std::vector<std::string> all;
    std::ifstream input(argv[1]);
    const unsigned rounds = atoi(argv[2]);
    const bool every = argc > 3; // Print each changed packet when comparing two parsers.
    for (std::string line; std::getline(input, line);)
    {
        if (line.empty())
            continue;
        if (line[0] == '#')
            families.push_back({line, {}});
        else
        {
            families.back().packets.push_back(unescaped(line));
            all.push_back(families.back().packets.back());
        }
    }
    for (const auto &family : families)
    {
        if (family.packets.empty())
            continue;
        printf("%s\n", family.title.c_str());
        for (const auto &raw : family.packets)
        {
            output.clear();
            parse(raw);
            printf("%s\n%s", escaped(raw.data(), raw.size()).c_str(), output.c_str());
        }
        Digest cut, random;
        Random source{0x9e3779b97f4a7c15u};
        const auto add = [&](Digest &digest, const std::string &raw) {
            output.clear();
            parse(raw);
            digest.add(output);
            if (every)
                printf("%s\n%s", escaped(raw.data(), raw.size()).c_str(), output.c_str());
        };
        for (const auto &raw : family.packets)
        {
            for (size_t length = raw.find(':') + 1; length < raw.size(); ++length)
                add(cut, raw.substr(0, length));
            for (unsigned n = 0; n < rounds; ++n)
                add(random, changed(all, raw, source));
        }
        printf("truncated %u: %016llx\n", cut.count, (unsigned long long)cut.value);
        printf("changed %u: %016llx\n", random.count, (unsigned long long)random.value);
    }
}
