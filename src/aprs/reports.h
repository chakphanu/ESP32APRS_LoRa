#pragma once

#include <cstddef>
#include <string_view>
#include "core/snapshot.h"
#include "position/data.h"

// Position reports of the three roles, ready for the TX queue. They write into
// storage of the caller and return the length, or zero with an empty text when
// the line does not fit. taskAPRS only. `extra` and `telemetry` go before the
// configured comment.
//
// Both tracker reports read only the given GNSS publication. The fixed one uses
// it for the Mic-E altitude, which has always come from the receiver.
size_t trackerReport(const fw::position::PositionData &fix, std::string_view extra, char *out, size_t capacity);
size_t fixedTrackerReport(const fw::position::PositionData &gnss, std::string_view extra, char *out, size_t capacity);

struct StationPosition
{
    double latitude;
    double longitude;
    double altitudeM;
};
size_t igateReport(const StationPosition &position, std::string_view telemetry, char *out, size_t capacity);
size_t digiReport(const StationPosition &position, std::string_view telemetry, char *out, size_t capacity);

void tracker_status(const char *text);
void igate_status(const char *text);
void digi_status(const char *text);

namespace fw::wx {
struct ReportPlan;
struct ReportFrame;
} // namespace fw::wx

namespace fw::aprs {

// Capture every setting of one WX report under one settings guard, then
// force the stored WX flags if needed. False when the settings are being
// edited; the caller retries later. taskAPRS only.
bool captureWeatherPlan(fw::wx::ReportPlan &plan);

// Choose the report position: the fixed one, or a current GNSS fix captured
// with the bounded wait. False on GNSS Busy, Empty or no fix: the report is
// deferred and an older fix is never used. Also updates mslAltitude.
bool selectWeatherPosition(fw::wx::ReportFrame &frame);

// Format the complete TNC2 weather report into frame.text from the frame's
// plan, position and sensors. Zero, with empty text, if it does not fit.
size_t formatWeatherReport(fw::wx::ReportFrame &frame);

// Result of one scheduled WX attempt. Outputs exist only when sensorsReady():
// the frame then holds one plan and one snapshot for every renderer.
struct WeatherAttempt {
    fw::wx::ReportFrame *frame = nullptr; // Null when it could not be allocated.
    bool planned = false;                 // The settings plan was captured.
    fw::data::ReadStatus sensors = fw::data::ReadStatus::Empty;
    bool positioned = false;              // A position was selected; history advanced.
    size_t length = 0;                    // TNC2 report in frame->text, or zero.

    bool sensorsReady() const
    {
        return frame && planned && sensors == fw::data::ReadStatus::Ok;
    }
};

// Run one scheduled attempt: capture the plan, copy the snapshot, select the
// position, advance the history exactly once and format the TNC2 report.
// Settings busy, a snapshot other than Ok or no position advance nothing.
// Each call is a new cycle: a retry after an empty report advances again
// with a new snapshot, as every legacy attempt did. taskAPRS only.
WeatherAttempt prepareWeatherReport();

} // namespace fw::aprs
