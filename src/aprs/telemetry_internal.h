#pragma once

#include "main.h"
#include "aprs/line.h"
#include "telemetry_frame.h"

// Preserve retained storage in the application.
extern dataTLMType systemTLM;

void sendTelemetry_0_metadata();
void sendTelemetry_0_data();
void sendTelemetry_trk_metadata(const fw::aprs::PositionTelemetryChannels &channels);
void sendTelemetry_igate_metadata(const fw::aprs::PositionTelemetryChannels &channels);
void sendTelemetry_digi_metadata(const fw::aprs::PositionTelemetryChannels &channels);
void getTelemetry_0();

namespace fw::aprs {

// Preserve the configured slot order, including invalid nonzero sensor IDs.
PositionTelemetryChannels selectPositionTelemetryChannels(const uint8_t (&selectors)[telemetryBase91Channels]);
struct PositionTelemetryPlan
{
    PositionTelemetryChannels channels;
    uint8_t precision[telemetryBase91Channels];
    float factor[telemetryBase91Channels];
    float offset[telemetryBase91Channels];
    uint32_t inputsVersion;
};

// Capture sensor selection and scaling together with the requested input version.
// Returns false and clears the plan if the settings guard is unavailable.
bool capturePositionTelemetryPlan(
    PositionTelemetryPlan &plan,
    const uint8_t (&selectors)[telemetryBase91Channels],
    const uint8_t (&precision)[telemetryBase91Channels],
    const float (&factor)[telemetryBase91Channels],
    const float (&offset)[telemetryBase91Channels]);
// Leaves the line as it is when a value is missing.
void appendPositionTelemetry(LineWriter &line, uint16_t sequence, const PositionTelemetryPlan &plan);

} // namespace fw::aprs
