#include "gnss/quality.h"
#include "quality_internal.h"
#include "position/gnss.h"
#include "rtos/latest.h"
#include <TinyGPS++.h>
#include <cstring>
#include <type_traits>

namespace fw::gnss {
namespace {

fw::data::Latest<fw::position::PositionData> latestPosition;

// Producer state, touched only from updatePosition() in taskGPS.
uint32_t parserFixSentences = 0;
uint32_t locationSeq = 0;

// Once expired, only a commit of that group can make it current again.
struct Freshness
{
    bool location;
    bool altitude;
    bool quality;
    bool motion;

    bool operator==(const Freshness &other) const
    {
        return location == other.location && altitude == other.altitude &&
               quality == other.quality && motion == other.motion;
    }
};

// The parser and its last successful publication can differ after a timeout.
Freshness live{};
Freshness publishedFreshness{};
bool published = false;

// TinyGPS++ 1.1.0 commits SAT/HDOP on every GGA. Their flags are ours
// to consume in readParser(). A location commit with no GGA is an RMC.
// Values, ages and sticky location/speed flags cannot identify a new fix.
void noteSentence(const TinyGPSPlus &gps)
{
    // A checksum counter wrapping through zero also reaches one.
    static uint32_t lastAccepted = 0;
    const uint32_t accepted = gps.passedChecksum();
    if (accepted == 1 && lastAccepted != 0)
    {
        // The first accepted sentence of a new parser can have the same
        // fix count as its predecessor. Keep the public sequence monotonic.
        parserFixSentences = 0;
        live = {};
    }
    lastAccepted = accepted;
    const bool gga = gps.satellites.isUpdated();
    if (gga)
        live.quality = true;
    const uint32_t fixes = gps.sentencesWithFix();
    if (fixes == parserFixSentences)
        return;
    parserFixSentences = fixes;
    ++locationSeq;
    live.location = true;
    if (gga)
        live.altitude = true;
    else
        live.motion = true;
}

// isValid() and age() are const and leave the parser update flags alone.
template <class Field>
bool current(const Field &field)
{
    return field.isValid() && field.age() <= kFixMaxAgeMs;
}

void expireFields(const TinyGPSPlus &gps)
{
    // age() is modulo 2^32. A small age after a full wrap cannot undo expiry.
    live.location = live.location && current(gps.location);
    live.altitude = live.altitude && current(gps.altitude);
    live.quality = live.quality && current(gps.satellites) && current(gps.hdop);
    live.motion = live.motion && current(gps.speed) && current(gps.course);
}

// TinyGPS++ getters clear update flags. Read their committed values from
// local copies; the pending fields need not be initialized before copying.
template <class Field>
void copyField(Field &local, const Field &source)
{
    static_assert(std::is_trivially_copyable_v<Field>);
    std::memcpy(&local, &source, sizeof(Field));
}

template <class Field, class Value>
Value readField(const Field &source, Value (Field::*read)())
{
    Field local;
    copyField(local, source);
    return (local.*read)();
}

fw::position::PositionData readParser(TinyGPSPlus &gps)
{
    TinyGPSLocation location;
    copyField(location, gps.location);
    fw::position::PositionData position{};
    position.locationUpdated = location.isUpdated();
    position.latitude = location.lat();
    position.longitude = location.lng();
    position.altitudeCm = readField<TinyGPSDecimal>(gps.altitude, &TinyGPSDecimal::value);
    position.speedCentiKnots = readField<TinyGPSDecimal>(gps.speed, &TinyGPSDecimal::value);
    position.courseDeg = readField(gps.course, &TinyGPSCourse::deg);
    // Only taskGPS reads these two parser fields, including their flags.
    position.quality = {gps.satellites.value(), gps.hdop.value()};
    position.date = readField(gps.date, &TinyGPSDate::value);
    position.time = readField(gps.time, &TinyGPSTime::value);
    position.source = fw::position::Source::Gnss;
    position.valid = live.location;
    position.timeValid = gps.time.isValid();
    position.altitudeValid = live.altitude;
    position.dateValid = gps.date.isValid();
    position.qualityValid = live.quality;
    position.motionValid = live.motion;
    position.locationSeq = locationSeq;
    return position;
}

void publishPosition(TinyGPSPlus &gps)
{
    const auto position = readParser(gps);
    if (latestPosition.publish(position, millis()))
    {
        publishedFreshness = live;
        published = true;
    }
}

} // namespace

bool initializePositions()
{
    return latestPosition.initialize();
}

fw::data::ReadStatus copyLatest(fw::position::PositionSnapshot &out)
{
    return latestPosition.copyLatest(out);
}

fw::data::ReadStatus capturePosition(fw::position::PositionSnapshot &out)
{
    return latestPosition.copyLatest(out, kPositionReadWaitTicks);
}

fw::data::ReadStatus captureFixQuality(FixQuality &out)
{
    return latestPosition.copyWith([&out](const fw::position::PositionSnapshot &snapshot) {
        // Placeholder (no GGA yet) or aged SAT/HDOP is no reading.
        if (!snapshot.value.qualityValid)
            return fw::data::ReadStatus::Empty;
        out = snapshot.value.quality;
        return fw::data::ReadStatus::Ok;
    }, kPositionReadWaitTicks);
}

FixQuality fixQuality()
{
    FixQuality quality{};
    if (captureFixQuality(quality) != fw::data::ReadStatus::Ok)
        return FixQuality{};
    return quality;
}

void invalidatePosition()
{
    latestPosition.invalidate();
    parserFixSentences = 0;
    live = {};
    publishedFreshness = {};
    // The empty publication is current until a new sentence commits.
    published = true;
}

void updatePosition(TinyGPSPlus &gps)
{
    // Count every commit even when the bounded publication times out.
    noteSentence(gps);
    expireFields(gps);
    publishPosition(gps);
}

void refreshPositionAge(TinyGPSPlus &gps)
{
    // Refresh never consumes a sentence twice, including on publish retry.
    expireFields(gps);
    if (published && !(live == publishedFreshness))
        publishPosition(gps);
}

} // namespace fw::gnss
