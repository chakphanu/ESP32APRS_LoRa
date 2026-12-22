#pragma once

// The intervals of a new device, in seconds. A file that lacks one gets the same.
namespace fw::settings::factory {

constexpr int beacon = 600; // of the IGate and the digipeater
constexpr int tracker = 600;
constexpr int standing = 600, moving = 30, turn = 5; // of SmartBeacon
constexpr int weather = 600;
constexpr int telemetry = 600, telemetryNames = 3600;
constexpr int sleep = 600;
constexpr int retry = 30; // of a message

} // namespace fw::settings::factory
