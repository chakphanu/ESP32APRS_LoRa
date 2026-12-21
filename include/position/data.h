#pragma once

#include "core/snapshot.h"
#include "gnss/quality.h"

namespace fw::position {

enum class Source : uint8_t { Fixed, Gnss };

struct PositionData {
    double latitude;
    double longitude;
    // Keep receiver units until projection. Fixed altitudes can be fractional.
    double altitudeCm;
    double courseDeg;
    int32_t speedCentiKnots;
    fw::gnss::FixQuality quality;
    uint32_t date; // DDMMYY
    uint32_t time; // HHMMSScc
    // Counts TinyGPS++ location commits (GGA or RMC carrying a fix). Written
    // only by the GNSS producer. It wraps, so compare with != only.
    uint32_t locationSeq;
    Source source;
    bool valid;
    bool timeValid;
    bool altitudeValid;
    bool dateValid;
    // Deprecated sticky parser flag: stays true on every later sentence after
    // the first location commit (GSV, no-fix GGA) until taskGPS reads the
    // parser location. Production code must use locationSeq instead.
    bool locationUpdated;
    // Satellites and HDOP. TinyGPS++ commits both on every GGA, with or
    // without a fix, so one bit covers the pair. False until the first GGA:
    // the zeros in `quality` are then placeholders, not a reading.
    bool qualityValid;
    // Speed and course. TinyGPS++ commits both only on an RMC with a fix, so
    // a GGA-only receiver never sets this bit and the zeros are placeholders.
    bool motionValid;

    double altitudeM() const { return altitudeCm / 100.0; }
    double altitudeFeet() const { return 3.2808399 * altitudeCm / 100.0; }
    double speedKmh() const { return 1.852 * speedCentiKnots / 100.0; }
    double speedKnots() const { return speedCentiKnots / 100.0; }

    int year() const { return 2000 + date % 100; }
    int month() const { return date / 100 % 100; }
    int day() const { return date / 10000; }
    int hour() const { return time / 1000000; }
    int minute() const { return time / 10000 % 100; }
    int second() const { return time / 100 % 100; }
};

// Every reader copies the whole value; keep it within one 64-byte block.
static_assert(sizeof(PositionData) <= 64, "PositionData grew past 64 bytes");

using PositionSnapshot = fw::data::Snapshot<PositionData>;

// Consumer-owned view of locationSeq. Each consumer keeps its own cursor, so
// no reader can consume another reader's update. A Busy or Empty read keeps
// the cursor, so a deferred read does not lose the pending update.
class LocationCursor {
public:
    bool advance(fw::data::ReadStatus status, const PositionData &value)
    {
        if (status != fw::data::ReadStatus::Ok)
            return false;
        const bool changed = value.locationSeq != seen_;
        seen_ = value.locationSeq;
        return changed && value.valid;
    }

private:
    uint32_t seen_ = 0;
};

inline PositionData fixed(double latitude, double longitude, double altitudeM)
{
    PositionData value{};
    value.latitude = latitude;
    value.longitude = longitude;
    value.altitudeCm = altitudeM * 100.0;
    value.source = Source::Fixed;
    value.valid = true;
    value.altitudeValid = true;
    return value;
}

} // namespace fw::position
