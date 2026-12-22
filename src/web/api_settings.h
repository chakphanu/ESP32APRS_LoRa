#pragma once

class AsyncWebServer;

namespace fw::web {

// The settings, below /api/v1/settings. All of it needs a login, reading too.
//
//   GET   GROUP        the fields with their limits, values and issues, and a tag
//   POST  GROUP/check  the same with {"values":{...}} applied, but not stored
//   PATCH GROUP        stores {"values":{...}} when the tag in If-Match is still
//                      the present one, and restarts what the group belongs to.
//                      The setup of a radio follows: see radio_pending in
//                      /api/v1/radio
//
// Groups: radio, radio2 (when built), transmit, server, weather, weather_sources
// and sensor/1 to sensor/10. In weather_sources 0 means no sensor, 3 the newest
// value of sensor 3 and 1003 its average. A value that is not sent
// stays as it is, even when it is refused now; its field then has an "issue". A
// secret is never sent, only whether one is set.
//
// 400 not this JSON or no such setting, 401 no login, 404 no such group, 412 changed
// by someone else, 413 body too long, 422 a value was refused and nothing was
// stored, 428 no If-Match, 503 busy. 412 and 422 have the fields as well.
void registerSettingsApi(AsyncWebServer &server);

} // namespace fw::web
