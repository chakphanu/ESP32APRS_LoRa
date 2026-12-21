#pragma once

#include "core/snapshot.h"
#include "position/data.h"

namespace fw::position {

// Text a display or web page shows for a GNSS value that the current read
// cannot supply. It replaces zeros and values from earlier reads.
inline constexpr char kUiUnavailable[] = "--";

// Which GNSS values one UI read may show. A false member renders
// kUiUnavailable. TinyGPS++ commits speed and course only together with a
// fix, so they share the location flag.
struct UiFields
{
    bool location; // latitude, longitude, speed and course
    bool altitude;
    bool quality; // satellites and HDOP
    bool date;
    bool time;
};

// Busy and Empty show nothing. Ok shows each value only if its valid bit is
// set. Satellites and HDOP have no valid bit in PositionData, so an Ok read
// shows them as published.
constexpr UiFields uiFields(fw::data::ReadStatus status, const PositionData &value)
{
    if (status != fw::data::ReadStatus::Ok)
        return UiFields{false, false, false, false, false};
    return UiFields{value.valid, value.altitudeValid, true, value.dateValid, value.timeValid};
}

// Reference point for distance and bearing to a received station.
enum class UiBase : uint8_t
{
    Gnss,       // the published GNSS fix
    Fixed,      // the configured IGate position
    Unavailable // the GNSS read was refused; show kUiUnavailable
};

// The fixed position stands in only where the GNSS has no fix: an Ok read
// without a valid location, or Empty because no sentence was published yet
// (GNSS disabled or not started). A refused read (Busy) never falls back.
constexpr UiBase selectUiBase(fw::data::ReadStatus status, const PositionData &value)
{
    switch (status)
    {
    case fw::data::ReadStatus::Ok:
        return value.valid ? UiBase::Gnss : UiBase::Fixed;
    case fw::data::ReadStatus::Empty:
        return UiBase::Fixed;
    default:
        return UiBase::Unavailable;
    }
}

// Read the base for one one-shot render (popup, packet page, last-heard
// event). Wait for the GNSS position at most kPositionReadWaitTicks, then copy the configured IGate position under a settings Read guard when
// selectUiBase() asks for it. Returns false, leaving the outputs unchanged,
// when either read is refused. Do not call while holding a settings guard.
bool captureUiBasePosition(double &latitude, double &longitude);

} // namespace fw::position
