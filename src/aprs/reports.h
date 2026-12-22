#pragma once

#include <Arduino.h>
#include "core/snapshot.h"
#include "position/data.h"

String getTimeStamp();
// Both read only the given GNSS publication. trk_fix_position uses it for the
// Mic-E altitude, which the fixed beacon has always taken from the receiver.
String trk_gps_postion(const fw::position::PositionData &fix, String comment);
String trk_fix_position(const fw::position::PositionData &gnss, String comment);
String igate_position(double lat, double lon, double alt, String comment);
String digi_position(double lat, double lon, double alt, String comment);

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
