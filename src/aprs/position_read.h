#pragma once

#include "position/gnss.h"

namespace fw::aprs {

// One bounded GNSS read for a beacon decision. Empty (no publication yet)
// reads as the receiver's pre-fix state: no location, no altitude, zero speed,
// course, satellites and HDOP, which is what TinyGPS++ reported before its
// first sentence. Busy returns false and leaves `out` untouched: the caller
// defers the decision to the next loop pass instead of acting on old or zero
// values.
inline bool readGnss(fw::position::PositionData &out)
{
    fw::position::PositionSnapshot snapshot;
    switch (fw::gnss::capturePosition(snapshot))
    {
    case fw::data::ReadStatus::Ok:
        out = snapshot.value;
        return true;
    case fw::data::ReadStatus::Empty:
        out = fw::position::PositionData{};
        out.source = fw::position::Source::Gnss;
        return true;
    default:
        return false;
    }
}

// The tracker reads GNSS at most once per loop pass, so the SmartBeacon tick
// and the beacon it triggers use one publication. A Busy result stays Busy for
// the rest of the pass.
class PassPosition
{
public:
    const fw::position::PositionData *get()
    {
        if (!read_)
        {
            read_ = true;
            ready_ = readGnss(value_);
        }
        return ready_ ? &value_ : nullptr;
    }

private:
    fw::position::PositionData value_{};
    bool read_ = false;
    bool ready_ = false;
};

} // namespace fw::aprs
