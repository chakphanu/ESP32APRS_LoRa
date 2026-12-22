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

// TinyGPS++ 1.1.0 counts a sentence with fix exactly when it commits the
// location (GGA or RMC with fix). updatePosition() runs after every accepted
// sentence, so each counter change is one commit. Reading the counter leaves
// the parser update flags alone. Use != so a parser reset still counts once.
uint32_t nextLocationSeq(const TinyGPSPlus &gps)
{
    const uint32_t fixes = gps.sentencesWithFix();
    if (fixes != parserFixSentences)
    {
        parserFixSentences = fixes;
        ++locationSeq;
    }
    return locationSeq;
}

// Validity of the values that age. Written to the snapshot by readParser().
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

// Producer state, touched only from taskGPS: the bits of the last successful
// publication. A failed publish leaves them behind, so the refresh retries.
Freshness publishedFreshness{};
bool published = false;

// isValid() and age() are const and leave the parser update flags alone.
template <class Field>
bool current(const Field &field)
{
    return field.isValid() && field.age() <= kFixMaxAgeMs;
}

Freshness freshness(const TinyGPSPlus &gps)
{
    return Freshness{current(gps.location), current(gps.altitude),
                     current(gps.satellites) && current(gps.hdop),
                     current(gps.speed) && current(gps.course)};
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
    const auto fresh = freshness(gps);
    position.valid = fresh.location;
    position.timeValid = gps.time.isValid();
    position.altitudeValid = fresh.altitude;
    position.dateValid = gps.date.isValid();
    position.qualityValid = fresh.quality;
    position.motionValid = fresh.motion;
    position.locationSeq = nextLocationSeq(gps);
    return position;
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

void updatePosition(TinyGPSPlus &gps)
{
    // Committed parser values remain available if publication times out.
    // Capture them again at the next accepted sentence. locationSeq is
    // counted here, so a commit missed by a timed-out publish still changes
    // the sequence that the next publication carries.
    const auto position = readParser(gps);
    if (latestPosition.publish(position, millis()))
    {
        publishedFreshness = Freshness{position.valid, position.altitudeValid,
                                       position.qualityValid, position.motionValid};
        published = true;
    }
}

void refreshPositionAge(TinyGPSPlus &gps)
{
    // Nothing published yet means nothing current to withdraw. A commit only
    // turns bits on inside a sentence, which updatePosition() publishes, so
    // in practice this republishes when a bit ages out. At most one bounded
    // publish attempt per loop pass; revision moves only on a change.
    if (!published || freshness(gps) == publishedFreshness)
        return;
    updatePosition(gps);
}

} // namespace fw::gnss
