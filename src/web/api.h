#pragma once

class AsyncWebServer;

namespace fw::web {

// The JSON interface of the pages in web/, below /api/v1. A new field may
// appear at any time. A change that breaks a client gets a new version.
//
//   GET system  host, version and the optional parts of this build
//   GET state   what is enabled, and the network connections
//   GET gnss    the position the device uses; null means not known now
//   GET radio   the state of each radio, the RadioLib code that explains why it
//               failed, and whether it only receives
//   GET weather the fields that have a sensor, by the keys of
//               settings/weather_sources, as a report would carry them now;
//               null means no valid reading. Speed is in km/h, temperature in
//               Celsius, rain, snow and water level in mm, pressure in hPa at
//               the station, current in A
//   GET sensors each sensor with its newest value, its average and the age of
//               the value in seconds; null means not known now
//
// These are public. They must not name the WiFi network or return a password,
// a key or a user name. tests/web_api fills the settings with marked secrets
// and searches every public answer for them.
void registerApi(AsyncWebServer &server);

} // namespace fw::web
