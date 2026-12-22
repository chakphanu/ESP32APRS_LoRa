// Known answers for the parts of a position report, from APRS101 1.0.1.
#include "position_text.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace fw::aprs;

template <typename Append>
static std::string text(Append append, size_t capacity = 80)
{
    char out[80];
    LineWriter line(out, capacity);
    append(line);
    return out;
}

static std::string coordinates(double lat, double lon, const char *extension = "")
{
    return text([&](LineWriter &line) { appendCoordinates(line, lat, lon, {'/', '-'}, extension); });
}

static std::string compressed(double lat, double lon, CompressedData data)
{
    return text([&](LineWriter &line) { appendCompressed(line, lat, lon, {'/', '>'}, data); });
}

int main()
{
    // Chapters 6 and 7.
    assert(coordinates(49.0583333, -72.0291667) == "4903.50N/07201.75W-");
    assert(coordinates(-0.5, 0.5, "088/036") == "0030.00S/00030.00E-088/036");
    // A minute that rounds to 60 carries into the degrees.
    assert(coordinates(13.99999, 99.99999) == "1400.00N/10000.00E-");
    assert(text([](LineWriter &line) { appendAltitude(line, 1234); }) == "/A=001234");
    assert(text([](LineWriter &line) { appendAltitude(line, -12); }) == "/A=-00012");

    // Chapter 9, page 40: 49 30 N, 72 45 W, course 88, speed 36.2 knots.
    const CompressedData moving = compressedMotion(88, 36, true);
    assert(moving.c == '7' && moving.s == 'P');
    // The example cuts the longitude to "<*e7"; this encoder rounds it.
    assert(compressed(49.5, -72.75, moving) == "/5L!!<*e8>7P_");
    // The nearest speed of the scale, whose steps are 8 percent of the speed and one knot.
    for (unsigned knots = 0; knots < 1019; ++knots)
    {
        const double read = std::pow(1.08, compressedMotion(88, knots, true).s - '!') - 1;
        assert(std::fabs(read - knots) <= (knots + 1) * 0.0393);
    }
    // "S]" means 10004.52 feet, and the encoder rounds down.
    const CompressedData high = compressedAltitude(10005);
    assert(high.c == 'S' && high.s == ']' && ((high.type - '!') & 0x18) == 0x10);
    assert(compressedNothing(false).c == ' ');
    assert(compressedRange(30).c == '{');
    assert(compressed(91, -181, moving).substr(1, 8) == "!!!!!!!!" && compressed(-91, 181, moving).substr(1, 8) == "{{{{{{{{");

    // Chapter 7: 360 is due north and 000 is unknown.
    assert(courseDegrees(0) == 360 && courseDegrees(0.99) == 360 && courseDegrees(360) == 360);
    assert(courseDegrees(1) == 1 && courseDegrees(359.99) == 359);
    assert(courseDegrees(-1) == 0 && courseDegrees(655.35) == 0);
    // Compressed, north is zero. '{' would announce a range.
    assert(compressedMotion(360, 36, true).c == '!' && compressedMotion(359, 36, true).c == 'z');

    assert(compressedMotion(88, 1018, true).s == '{' && compressedMotion(88, 1100, true).c == ' ');

    // Chapter 10: 33 25.64 N, 112 07.74 W, Returning, 20 knots, 251 degrees.
    const MiceText mice({33.4273333f, -112.129f, 20, 251, 61, 4, {'/', 'j'}});
    assert(!strcmp(mice.destination, "S32UVT") && !strncmp(mice.info, "`(_fn\"Oj/", 9));
    assert(!strcmp(mice.info + 9, "\"4T}"));

    // The tens of a speed are the letters from 'l' on, and from 200 the digits from '0'.
    const auto fast = [](uint16_t knots) { return MiceText({33, -112, knots, 88, 0, 7, {'/', 'j'}}); };
    assert(!strncmp(fast(199).info + 4, "\x7fzt", 3));
    assert(!strncmp(fast(200).info + 4, "0 t", 3));

    // 180 degrees would read as 100. 179 59.99 is the nearest.
    const MiceText dateLine({0, 180, 0, 0, 0, 7, {'/', 'j'}});
    assert(!strncmp(dateLine.info, "`kW\x7f", 4));

    // Chapter 11, and the time of a tracker in UTC.
    const Timestamp stamp(1700000000);
    assert(!strcmp(stamp.text, "142213z"));
    assert(text([&](LineWriter &line) { appendObject(line, "LEADER", stamp); }) == ";LEADER   *142213z");
    assert(text([&](LineWriter &line) { appendObject(line, "NINECHARS", stamp); }) == ";NINECHARS*142213z");
    assert(text([](LineWriter &line) { appendItem(line, "AID #2"); }) == ")AID #2!");
    assert(text([](LineWriter &line) { appendItem(line, "AID_2!"); }) == ")AID-2-!");
    assert(text([&](LineWriter &line) { appendObject(line, "AID_2!", stamp); }) == ";AID_2!   *142213z");

    // A part that does not fit leaves nothing.
    assert(text([](LineWriter &line) { appendCoordinates(line, 1, 1, {'/', '-'}); }, 19).empty());
    assert(text([&](LineWriter &line) { appendCompressed(line, 1, 1, {'/', '-'}, moving); }, 13).empty());
    puts("Position text passed");
}
