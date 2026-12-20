#pragma once

#include <stddef.h>
#include <stdint.h>

namespace fw::aprs {

enum class TelemetryKind : uint8_t { Station, Object, Item };

struct TelemetryOwner
{
    char callsign[10];
    char name[10];
    TelemetryKind kind;
};

// A bounded view of the payload's TNC2 header and information field.
// The pointers borrow the source buffer and never outlive it.
struct Tnc2Payload
{
    const char *source;
    const char *sourceEnd;
    const char *info;
    const char *end;
};

Tnc2Payload tnc2Payload(const char *raw, size_t length, bool unwrap = true);
bool objectName(const Tnc2Payload &payload, char (&name)[10]);
bool mayHaveTelemetry(const Tnc2Payload &payload);
// Resolve the owner of a frame known to carry telemetry.
bool telemetryOwner(const Tnc2Payload &payload, TelemetryOwner &owner);
bool sameTelemetryOwner(const TelemetryOwner &a, const TelemetryOwner &b);

} // namespace fw::aprs
