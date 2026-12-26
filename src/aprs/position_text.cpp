#include "position_text.h"

#include <cmath>

namespace fw::aprs {

Timestamp::Timestamp(time_t now)
{
    struct tm utc;
    gmtime_r(&now, &utc);
    LineWriter(text, sizeof(text)).format("%02d%02d%02dz", utc.tm_mday, utc.tm_hour, utc.tm_min);
}

void appendObject(LineWriter &line, std::string_view name, const Timestamp &time)
{
    line.format(";%-9.*s*%s", int(name.size()), name.data(), time.text);
}

static void appendItemName(LineWriter &line, std::string_view name)
{
    // These two end the name of an item, so they cannot be a part of it.
    for (const char c : name)
        line.append(c == '!' || c == '_' ? '-' : c);
}

void appendItem(LineWriter &line, std::string_view name)
{
    line.append(')');
    appendItemName(line, name);
    line.append('!');
}

void appendPositionIdentity(LineWriter &line, const Route &route, std::string_view name, bool timestamp)
{
    if (!hasPositionName(name))
        appendStation(line, route);
    else if (timestamp)
        line.append(name); // Objects keep the full name.
    else
        appendItemName(line, name);
}

namespace {

// Hundredths of a minute, rounded once so that 59.999 carries into the degrees.
struct Angle
{
    explicit Angle(float value)
    {
        const int32_t total = (int32_t)(fabsf(value) * 6000.0f + 0.5f);
        degrees = total / 6000;
        minutes = total % 6000 / 100;
        hundredths = total % 100;
    }
    int degrees, minutes, hundredths;
};

} // namespace

void appendCoordinates(LineWriter &line, float latitude, float longitude, Symbol symbol, const char *extension)
{
    const Angle lat(latitude), lon(longitude);
    line.format("%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", lat.degrees, lat.minutes, lat.hundredths,
                latitude < 0 ? 'S' : 'N', symbol.table, lon.degrees, lon.minutes, lon.hundredths,
                longitude < 0 ? 'W' : 'E', symbol.code, extension);
}

unsigned courseDegrees(double course)
{
    if (!(course >= 0 && course < 361))
        return 0;
    return course < 1 ? 360 : (unsigned)course;
}

void appendAltitude(LineWriter &line, int feet) { line.format("/A=%06d", feet); }

namespace {

constexpr int base91Highest = 90;
constexpr char base91(int value) { return char('!' + (value < 0 ? 0 : value > base91Highest ? base91Highest : value)); }

// The T byte: a current or an old fix, the NMEA source, and the origin.
constexpr int typeCurrent = 0x20, typeGga = 0x10, typeRmc = 0x18, typeOther = 0x06;

constexpr char motionType(bool currentFix)
{
    return char('!' + (currentFix ? typeCurrent : 0) + typeRmc + typeOther);
}

void appendBase91Angle(char *out, long value)
{
    constexpr long highest = 91L * 91 * 91 * 91 - 1;
    if (value < 0)
        value = 0;
    if (value > highest)
        value = highest;
    for (int i = 3; i >= 0; --i, value /= 91)
        out[i] = char('!' + value % 91);
}

} // namespace

CompressedData compressedMotion(unsigned course, unsigned knots, bool currentFix)
{
    // The nearest step. The highest is 1.08^90 - 1, about 1,018 knots.
    const int speed = (int)lround(log((double)knots + 1.0) / log(1.08));
    if (speed > base91Highest)
        return compressedNothing(currentFix);
    // North is zero here: 360 / 4 would be '{', which announces a range.
    return {base91(course % 360 / 4), base91(speed), motionType(currentFix)};
}

CompressedData compressedNothing(bool currentFix) { return {' ', ' ', motionType(currentFix)}; }

CompressedData compressedAltitude(int feet)
{
    const int cs = feet > 0 ? (int)(log((double)feet) / log(1.002)) : 0;
    return {base91(cs / 91), base91(cs % 91), char('!' + typeCurrent + typeGga)};
}

CompressedData compressedRange(unsigned code) { return {'{', base91(code), '!'}; }

void appendCompressed(LineWriter &line, double latitude, double longitude, Symbol symbol, CompressedData data)
{
    char text[13];
    // The formulas of APRS101 on the binary value. A detour over printed
    // minutes loses more than a kilometre where the minutes carry.
    appendBase91Angle(text, (long)((90.0 - latitude) * 380926.0 + 0.5));
    appendBase91Angle(text + 4, (long)((180.0 + longitude) * 190463.0 + 0.5));
    text[8] = symbol.code;
    text[9] = data.c;
    text[10] = data.s;
    text[11] = data.type;
    text[12] = '\0';
    // Only in this format a digit as overlay travels as a letter, a to j.
    const bool digit = symbol.table >= '0' && symbol.table <= '9';
    if (symbol.table)
        line.append(digit ? char(symbol.table - '0' + 'a') : symbol.table);
    line.append(static_cast<const char *>(text));
}

// After the encoder of RadioLib, https://github.com/jgromes/RadioLib/issues/430
MiceText::MiceText(const MicePosition &position)
{
    const Angle lat(position.latitude);
    Angle lon(position.longitude);
    if (lon.degrees >= 180) // The format ends at 179 degrees and 59.99 minutes.
        lon.degrees = 179, lon.minutes = 59, lon.hundredths = 99;
    const int digits[6] = {lat.degrees / 10, lat.degrees % 10, lat.minutes / 10,
                           lat.minutes % 10, lat.hundredths / 10, lat.hundredths % 10};
    // Message bits A, B, C, then north, longitude offset and west.
    const bool flags[6] = {bool(position.message & 4), bool(position.message & 2), bool(position.message & 1),
                           position.latitude >= 0, lon.degrees >= 100 || lon.degrees < 10, position.longitude < 0};
    for (int i = 0; i < 6; ++i)
        destination[i] = char((flags[i] ? 'P' : '0') + digits[i]);
    destination[6] = '\0';

    int degrees = lon.degrees;
    if (degrees <= 9)
        degrees += 118;
    else if (degrees <= 99)
        degrees += 28;
    else if (degrees <= 109)
        degrees += 8;
    else
        degrees -= 72;

    // Speeds from 200 knots continue below the printable tens. The format ends
    // at 799; a faster position goes out with speed and course unknown.
    const bool known = position.knots < 800;
    const unsigned knots = known ? position.knots : 0, course = known ? position.course : 0;

    char *out = info;
    *out++ = '`'; // Current GPS data.
    *out++ = char(degrees);
    *out++ = char(lon.minutes + (lon.minutes <= 9 ? 88 : 28));
    *out++ = char(lon.hundredths + 28);
    *out++ = char(knots / 10 + (knots < 200 ? 'l' : 28));
    *out++ = char(knots % 10 * 10 + course / 100 + 32);
    *out++ = char(course % 100 + 28);
    *out++ = position.symbol.code;
    *out++ = position.symbol.table;
    if (position.altitudeM)
    {
        const int altitude = *position.altitudeM + 10000;
        *out++ = char(altitude / 8281 + '!');
        *out++ = char(altitude % 8281 / 91 + '!');
        *out++ = char(altitude % 91 + '!');
        *out++ = '}';
    }
    *out = '\0';
}

} // namespace fw::aprs
