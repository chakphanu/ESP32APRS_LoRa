#pragma once

#include "main.h"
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
void appendPositionTelemetry(String &comment, uint16_t sequence, const PositionTelemetryChannels &channels,
                             const uint8_t (&precision)[telemetryBase91Channels],
                             const float (&offset)[telemetryBase91Channels]);

} // namespace fw::aprs
