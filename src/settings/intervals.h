#pragma once

// The shortest intervals that a setting may have, in seconds. With less the device sends
// without a pause and nobody else gets through, so a load raises them too.
namespace fw::settings::shortest {

constexpr int beacon = 10; // of the IGate and the digipeater
constexpr int weather = 10;
constexpr int telemetry = 10; // and its names
constexpr int tracker = 5;
constexpr int standing = 60, moving = 10, turn = 1; // of SmartBeacon
constexpr int retry = 1;                            // of a message

} // namespace fw::settings::shortest
