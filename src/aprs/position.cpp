#include "reports.h"
#include "main.h"
#include "aprs/beacon.h"
#include "aprs/position.h"
#include "aprs/station.h"
#include "position_text.h"
#include <parse_aprs.h>

using namespace fw::aprs;

namespace {

constexpr char trackerDestination[] = "APE32A";
constexpr char stationDestination[] = "APE32L";
constexpr uint8_t miceOff = 8;

// A position without a symbol cannot be decoded. Use the factory symbol of
// the role if the setting is empty.
Symbol symbolOf(const char (&setting)[3], Symbol factory)
{
    return setting[0] && setting[1] ? Symbol{setting[0], setting[1]} : factory;
}
bool isName(const char *setting) { return strlen(setting) >= 3; }

// The course/speed field has three digits. A faster reading is a receiver
// error and is left out like a missing one.
bool hasMotion(const fw::position::PositionData &fix)
{
    return fix.motionValid && fix.speedKnots() < 1000;
}

struct Motion
{
    unsigned course; // As from courseDegrees().
    uint16_t knots;
    bool known;
};

// Course and speed from the receiver. Without its reading they come from the way
// since the previous report, unless that is too short in time or too long to tell.
// Also makes this position the previous one.
Motion trackerMotion(const fw::position::PositionData &fix, time_t now)
{
    Motion motion{};
    if (hasMotion(fix))
    {
        motion.knots = (uint16_t)fix.speedKnots();
        // The course of a receiver that stands still has no meaning.
        motion.course = motion.knots ? courseDegrees(fix.courseDeg) : 0;
        motion.known = true;
    }
    else if (LastLng != 0 && LastLat != 0)
    {
        const double km = aprsParse.distance(LastLng, LastLat, fix.longitude, fix.latitude);
        const time_t elapsed = now - lastTimeStamp;
        if (km <= 50 && elapsed > 10)
        {
            // Two equal positions have no direction between them.
            if (km > 0)
                motion.course = courseDegrees(aprsParse.direction(LastLng, LastLat, fix.longitude, fix.latitude));
            // Up to about 8,800 knots. The formats leave out what they cannot carry.
            motion.knots = (uint16_t)(km / ((double)elapsed / 3600) * 0.53996);
            motion.known = true;
        }
    }
    LastLat = fix.latitude;
    LastLng = fix.longitude;
    lastTimeStamp = now;
    return motion;
}

// SmartBeacon shows whether the station moves. This also clears a speed below
// the limit, as the scheduler expects after a report.
Symbol trackerSymbol()
{
    if (!config.trk_smartbeacon)
        return symbolOf(config.trk_symbol, {'/', '['});
    if (SB_SPEED >= config.trk_lspeed)
        return symbolOf(config.trk_symmove, {'/', '>'});
    SB_SPEED = 0;
    return symbolOf(config.trk_symstop, {'\\', '>'});
}

// A slow station reports its altitude, or its range without a good fix.
CompressedData trackerData(const Motion &motion, int feet, bool currentFix)
{
    if (motion.knots <= 5 && feet > 0)
        return currentFix ? compressedAltitude(feet) : compressedRange(config.rf.power ? 30 : 10);
    return motion.known ? compressedMotion(motion.course, motion.knots, currentFix) : compressedNothing(currentFix);
}

bool trackerUsesMice()
{
    return config.trk_compress && !isName(config.trk_item) && !config.trk_timestamp &&
           config.trk_mice_type != miceOff;
}

void appendPrefix(LineWriter &line, const char *name, bool timestamp)
{
    if (timestamp && isName(name))
        appendObject(line, name, Timestamp(time(nullptr)));
    else if (timestamp)
        line.append('/').append(Timestamp(time(nullptr)).text);
    else if (isName(name))
        appendItem(line, name);
    else
        line.append('!');
}

void appendMice(LineWriter &line, const MicePosition &position)
{
    const MiceText mice(position);
    appendHeader(line, trackerRoute(), mice.destination);
    line.append(static_cast<const char *>(mice.info));
}

// The report of a station that does not move: IGate or digipeater.
size_t stationReport(const Route &route, const char *name, bool timestamp, const StationPosition &position,
                     Symbol symbol, const char *phg, std::string_view telemetry, const char *comment,
                     char *out, size_t capacity)
{
    LineWriter line(out, capacity);
    appendHeader(line, route, stationDestination);
    appendPrefix(line, name, timestamp);
    appendCoordinates(line, position.latitude, position.longitude, symbol);
    line.append(phg);
    if (position.altitudeM > 0)
        appendAltitude(line, (int)(position.altitudeM * 3.28F));
    line.append(telemetry).append(comment);
    return line.length();
}

} // namespace

size_t trackerReport(const fw::position::PositionData &fix, std::string_view extra, char *out, size_t capacity)
{
    LineWriter line(out, capacity);
    const time_t now = time(nullptr);
    if (lastTimeStamp == 0)
        lastTimeStamp = now;
    const Symbol symbol = trackerSymbol();

    if (!fix.valid)
    {
        appendHeader(line, trackerRoute(), trackerDestination);
        line.append('>').append(config.trk_item).append(' ');
    }
    else
    {
        const Motion motion = trackerMotion(fix, now);
        const bool sendAltitude = config.trk_altitude && fix.altitudeValid;
        if (trackerUsesMice())
        {
            appendMice(line, {(float)fix.latitude, (float)fix.longitude, motion.knots, motion.course,
                              sendAltitude ? std::optional<int>(fix.altitudeM()) : std::nullopt,
                              config.trk_mice_type, symbol});
        }
        else if (config.trk_compress)
        {
            // The GNSS fix type needs a current GGA reading; placeholder
            // or aged satellites never count.
            const bool currentFix = fix.qualityValid && fix.quality.satellites > 3;
            appendHeader(line, trackerRoute(), trackerDestination);
            appendPrefix(line, config.trk_item, config.trk_timestamp);
            appendCompressed(line, fix.latitude, fix.longitude, symbol,
                             trackerData(motion, sendAltitude ? (int)fix.altitudeFeet() : 0, currentFix));
        }
        else
        {
            // Without a speed/course reading the CSE/SPD extension is omitted.
            char extension[24] = "";
            if (hasMotion(fix))
                snprintf(extension, sizeof(extension), "%03u/%03d", courseDegrees(fix.courseDeg), (int)fix.speedKnots());
            appendHeader(line, trackerRoute(), trackerDestination);
            appendPrefix(line, config.trk_item, config.trk_timestamp);
            appendCoordinates(line, fix.latitude, fix.longitude, symbol, extension);
            if (sendAltitude)
                appendAltitude(line, (int)fix.altitudeFeet());
        }
    }
    line.append(extra).append(config.trk_comment);
    return line.length();
}

size_t fixedTrackerReport(std::string_view extra, char *out, size_t capacity)
{
    LineWriter line(out, capacity);
    const Symbol symbol = symbolOf(config.trk_symbol, {'/', '['});
    const bool sendAltitude = config.trk_altitude;
    if (trackerUsesMice())
    {
        appendMice(line, {config.trk_lat, config.trk_lon, 0, 0,
                          sendAltitude ? std::optional<int>(config.trk_alt) : std::nullopt,
                          config.trk_mice_type, symbol});
    }
    else
    {
        const int feet = sendAltitude ? (int)(config.trk_alt * 3.28F) : 0;
        appendHeader(line, trackerRoute(), trackerDestination);
        if (config.trk_compress)
        {
            appendPrefix(line, config.trk_item, config.trk_timestamp);
            appendCompressed(line, config.trk_lat, config.trk_lon, symbol, trackerData({0, 0, true}, feet, true));
        }
        else
        {
            appendPrefix(line, config.trk_item, config.trk_timestamp);
            appendCoordinates(line, config.trk_lat, config.trk_lon, symbol);
            if (sendAltitude && config.trk_alt > 0)
                appendAltitude(line, feet);
        }
    }
    line.append(extra).append(config.trk_comment);
    return line.length();
}

size_t igateReport(const StationPosition &position, std::string_view telemetry, char *out, size_t capacity)
{
    return stationReport(igateRoute(), config.igate_object, config.igate_timestamp, position,
                         symbolOf(config.igate_symbol, {'L', 'z'}), config.igate_phg, telemetry, config.igate_comment,
                         out, capacity);
}

size_t digiReport(const StationPosition &position, std::string_view telemetry, char *out, size_t capacity)
{
    return stationReport(digiRoute(), "", config.digi_timestamp, position, symbolOf(config.digi_symbol, {'L', '#'}),
                         config.digi_phg, telemetry, config.digi_comment, out, capacity);
}
