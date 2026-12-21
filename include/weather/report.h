#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/snapshot.h"
#include "position/data.h"
#include "sensors/snapshot.h"
#include "storage/weather_log.h"
#include "weather/binding.h"
#include "weather/data.h"

namespace fw::wx {

// Every setting one WX report uses, read under a single settings guard.
// Text fields are always NUL terminated.
struct ReportPlan {
    Plan bindings;          // Channel 0 when the field is disabled.
    uint32_t inputsVersion; // Expected SensorSnapshot inputs version.
    uint16_t interval;      // Seconds between successful reports.

    // Position of the station.
    bool gnss;   // Report the GNSS position instead of the fixed one.
    float lat;   // Fixed position.
    float lon;
    float alt;   // Metres.

    // TNC2 header and APRS options.
    // Sized one past the settings fields so an unterminated full-width value
    // is kept whole, as the legacy formatter printed it.
    char mycall[11];
    uint8_t ssid;
    uint8_t path;      // Path selector; 13..16 use pathText.
    char pathText[73];
    char comment[26];
    bool objectReport; // An object name of at least three characters is set.
    char object[10];   // Nine characters, space padded, when objectReport.
    uint8_t objectLength; // Name length before padding, at most nine.
    bool timestamp;    // Effective option: objects always carry a timestamp.

    // Routing.
    uint8_t channels; // RF_CHANNEL, INET_CHANNEL and RF2_CHANNEL bits.
    bool mqtt;        // MQTT enabled with the WX topic selected.
    bool log;         // LOG_WX selected.
    bool flagsStale;  // reportFlagsStale() under the plan guard.

    fw::storage::WeatherColumns columns;
};

// One report attempt. taskAPRS owns the frame, renders every output of a cycle
// from it and reuses it for the next attempt. Nothing in it is shared.
struct ReportFrame {
    ReportPlan plan;
    fw::sensor::SensorSnapshot sensors;
    fw::position::PositionData station; // Position of the report.
    fw::position::PositionData gnss;    // Latest GNSS publication, for the log clock.
    bool gnssBusy;                      // The GNSS read for the log was deferred.
    WeatherData view;                   // Scratch projection for one renderer.
    char text[500];                     // One formatted message at a time.
};

// The report owner's frame, allocated on first use and kept for the boot.
// Null when the allocation failed; a later call tries again. taskAPRS only.
ReportFrame *reportFrame();

// Fill the field bindings from the settings. The caller holds the settings
// guard (or runs without a settings mutex) and captures the rest of its plan
// under the same guard.
void readBindings(Plan &plan);

// True if the stored wx_flage, or wx_timestamp of an object report, differs
// from the value every report forces. Settings guard held, like readBindings.
bool reportFlagsStale(bool objectReport);

// Force the stored wx_flage to all fields, and wx_timestamp on for an object
// report, in one edit. Call with no settings guard held, only after
// reportFlagsStale returned true. The plan in use is not affected.
void forceReportFlags(bool objectReport);

// Copy the latest sensor snapshot for frame.plan. The frame is unchanged
// unless the result is Ok. Call with no settings guard held.
fw::data::ReadStatus readSensors(ReportFrame &frame);

// Advance gust and rain history exactly once for a new scheduled cycle that
// consumed frame.sensors. Renderers and retransmission never call this.
// Return false if the history did not advance.
bool advanceCycle(const ReportFrame &frame);

// Id of the last advanced cycle, zero before the first. taskAPRS only.
uint32_t lastCycle();

// Project and format the APRS weather payload. Pure apart from frame.view.
size_t renderAprs(ReportFrame &frame, char *out, size_t capacity);

// Project and format JSON at time(nullptr). Never advances the history.
size_t renderJson(ReportFrame &frame, bool average, char *out, size_t capacity);

} // namespace fw::wx
