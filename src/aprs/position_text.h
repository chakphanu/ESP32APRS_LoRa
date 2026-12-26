#pragma once

#include "aprs/line.h"
#include <cstdint>
#include <ctime>
#include <optional>

// Parts of a position report. Every input is an argument: no settings, clock
// or state of the station.
namespace fw::aprs {

struct Symbol
{
    char table;
    char code;
};

// "DDHHMMz" in UTC.
struct Timestamp
{
    explicit Timestamp(time_t now);
    char text[8];
};

// Settings shorter than three bytes report under the station call.
// The same on-air name identifies a report in telemetry and on the display.
constexpr bool hasPositionName(std::string_view name) { return name.size() >= 3; }
void appendPositionIdentity(LineWriter &line, const Route &route, std::string_view name, bool timestamp);

// What comes before the coordinates. An object name is padded to nine
// characters and always carries a time.
void appendObject(LineWriter &line, std::string_view name, const Timestamp &time);
void appendItem(LineWriter &line, std::string_view name);

// "DDMM.hhN/DDDMM.hhE>" followed by a data extension, which may be empty.
void appendCoordinates(LineWriter &line, float latitude, float longitude, Symbol symbol,
                       const char *extension = "");
// "/A=001234", in feet.
void appendAltitude(LineWriter &line, int feet);

// Whole degrees as APRS sends them: 1 to 360 with 360 for due north, and 0 for
// a course that is not known. A value that is not a direction gives 0.
unsigned courseDegrees(double course);

// The c, s and T bytes of a compressed position (APRS101 chapter 9).
struct CompressedData
{
    char c, s, type;
};
// Course as from courseDegrees(). Nothing for a speed above the format.
CompressedData compressedMotion(unsigned course, unsigned knots, bool currentFix);
// Blank c and s: neither course nor speed is known.
CompressedData compressedNothing(bool currentFix);
CompressedData compressedAltitude(int feet);
CompressedData compressedRange(unsigned code);
void appendCompressed(LineWriter &line, double latitude, double longitude, Symbol symbol, CompressedData data);

// Mic-E puts a part of the position into the destination address (chapter 10).
struct MicePosition
{
    float latitude;
    float longitude;
    unsigned knots;
    unsigned course;
    std::optional<int> altitudeM; // Zero meters is distinct from no reading.
    uint8_t message; // Bits A, B and C, 7 is off duty.
    Symbol symbol;
};
struct MiceText
{
    explicit MiceText(const MicePosition &position);
    char destination[7];
    char info[14];
};

} // namespace fw::aprs
