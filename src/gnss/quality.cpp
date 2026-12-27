#include "gnss/quality.h"
#include "quality_internal.h"
#include "position/gnss.h"
#include "rtos/latest.h"
#include <TinyGPS++.h>
#include <cstring>
#include <new>
#include <type_traits>

namespace fw::gnss {
namespace {

// Keep receiver timestamps private to the store. A GSV or a no-fix GGA
// advances publishedMs without renewing the previous location.
struct CommitTimes
{
    uint32_t location;
    uint32_t altitude;
    uint32_t quality;
    uint32_t motion;
};

struct Publication
{
    fw::position::PositionData position;
    CommitTimes commits;
};

fw::data::Latest<Publication> latestPosition;
using Snapshot = fw::data::Snapshot<Publication>;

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

// TinyGPS++ leaves staged values in place across '$' and even across
// rejected checksums. Reset a field only when the parser committed it
// without input. A reconnect alone never withdraws the last good snapshot.
template <class Field>
void discardField(Field &field)
{
    static_assert(std::is_trivially_destructible_v<Field>);
    field.~Field();
    void *storage = &field;
    std::memset(storage, 0, sizeof(Field));
    ::new (storage) Field;
}

// TinyGPS++ 1.1.0 commits SAT/HDOP on every GGA. Their flags are ours
// to consume in readParser(). A location commit with no GGA is an RMC.
// Values, ages and sticky location/speed flags cannot identify a new fix.
void noteSentence(TinyGPSPlus &gps, SentenceTerms terms)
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
    if ((gga || terms.rmc) && !terms.has(1))
        discardField(gps.time);
    if (terms.rmc && !terms.has(9))
        discardField(gps.date);
    if (gga)
    {
        if (!terms.has(7))
            discardField(gps.satellites);
        if (!terms.has(8))
            discardField(gps.hdop);
        live.quality = true;
    }
    const uint32_t fixes = gps.sentencesWithFix();
    if (fixes == parserFixSentences)
        return;
    parserFixSentences = fixes;
    ++locationSeq;
    // Latitude, hemisphere, longitude and hemisphere must travel together.
    const unsigned first = gga ? 2 : 3;
    if (!terms.has(first) || !terms.has(first + 1) || !terms.has(first + 2) || !terms.has(first + 3))
        discardField(gps.location);
    live.location = true;
    if (gga)
    {
        if (!terms.has(9))
            discardField(gps.altitude);
        live.altitude = true;
    }
    else
    {
        if (!terms.has(7))
            discardField(gps.speed);
        if (!terms.has(8))
            discardField(gps.course);
        live.motion = true;
    }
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
    // Sample before age() so a tick during sampling can only shorten
    // validity. TinyGPS++ commits satellites before HDOP, speed before
    // course. The earlier commit limits each pair.
    const uint32_t now = millis();
    const CommitTimes commits{now - gps.location.age(), now - gps.altitude.age(),
                              now - gps.satellites.age(), now - gps.speed.age()};
    if (latestPosition.publish({readParser(gps), commits}, now))
    {
        publishedFreshness = live;
        published = true;
    }
}

// Check freshness after the bounded copy, outside the mutex. The producer
// may still be in connect() or have timed out publishing an expiration.
fw::data::ReadStatus readPosition(fw::position::PositionSnapshot &out, TickType_t wait)
{
    CommitTimes commits{};
    const auto status = latestPosition.copyWith([&](const Snapshot &snapshot) {
        out = {snapshot.value.position, snapshot.revision, snapshot.publishedMs};
        commits = snapshot.value.commits;
        return fw::data::ReadStatus::Ok;
    }, wait);
    if (status == fw::data::ReadStatus::Ok)
    {
        const uint32_t now = millis();
        auto &position = out.value;
        position.valid &= now - commits.location <= kFixMaxAgeMs;
        position.altitudeValid &= now - commits.altitude <= kFixMaxAgeMs;
        position.qualityValid &= now - commits.quality <= kFixMaxAgeMs;
        position.motionValid &= now - commits.motion <= kFixMaxAgeMs;
    }
    return status;
}

} // namespace

bool initializePositions()
{
    return latestPosition.initialize();
}

fw::data::ReadStatus copyLatest(fw::position::PositionSnapshot &out)
{
    return readPosition(out, 0);
}

fw::data::ReadStatus capturePosition(fw::position::PositionSnapshot &out)
{
    return readPosition(out, kPositionReadWaitTicks);
}

fw::data::ReadStatus captureFixQuality(FixQuality &out)
{
    FixQuality quality{};
    uint32_t committed = 0;
    const auto status = latestPosition.copyWith([&](const Snapshot &snapshot) {
        if (!snapshot.value.position.qualityValid)
            return fw::data::ReadStatus::Empty;
        quality = snapshot.value.position.quality;
        committed = snapshot.value.commits.quality;
        return fw::data::ReadStatus::Ok;
    }, kPositionReadWaitTicks);
    if (status != fw::data::ReadStatus::Ok)
        return status;
    if (static_cast<uint32_t>(millis()) - committed > kFixMaxAgeMs)
        return fw::data::ReadStatus::Empty;
    out = quality;
    return fw::data::ReadStatus::Ok;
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

void updatePosition(TinyGPSPlus &gps, SentenceTerms terms)
{
    // Count every commit even when the bounded publication times out.
    noteSentence(gps, terms);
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
