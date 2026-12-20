#pragma once

#include "main.h"
#include "encoding.h"

// Preserve retained storage in the application.
extern dataTLMType systemTLM;

void sendTelemetry_0_metadata();
void sendTelemetry_0_data();
void sendTelemetry_trk(char *raw, int dly_ms);
void sendTelemetry_igate(char *raw, int dly_ms);
void sendTelemetry_digi(char *raw, int dly_ms);
void getTelemetry_0();

namespace fw::aprs {

struct PositionTelemetryChannels
{
    struct Channel
    {
        uint8_t slot;
        uint8_t sensorId;
    };
    Channel entries[telemetryBase91Channels];
    uint8_t count;
};

// Preserve the configured slot order, including invalid nonzero sensor IDs.
PositionTelemetryChannels selectPositionTelemetryChannels(const uint8_t (&selectors)[telemetryBase91Channels]);
void appendPositionTelemetry(String &comment, uint16_t sequence, const PositionTelemetryChannels &channels,
                             const uint8_t (&precision)[telemetryBase91Channels],
                             const float (&offset)[telemetryBase91Channels]);

} // namespace fw::aprs
