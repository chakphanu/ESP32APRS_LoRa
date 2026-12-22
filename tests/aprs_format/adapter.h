#pragma once

// The only part of this test that knows the formatter interfaces. The recorded
// lines stay the same when these calls change.
#include "aprs/reports.h"
#include "message.h"

static String trackerLine(const fw::position::PositionData &fix, const char *extra)
{
    return trk_gps_postion(fix, extra);
}

static String fixedTrackerLine(const fw::position::PositionData &fix, const char *extra)
{
    return trk_fix_position(fix, extra);
}

static String igateLine(double lat, double lon, double alt, const char *extra)
{
    String line = igate_position(lat, lon, alt, "");
    line += extra;
    line += String(config.igate_comment);
    return line;
}

static String digiLine(double lat, double lon, double alt, const char *extra)
{
    String line = digi_position(lat, lon, alt, "");
    line += extra;
    line += String(config.digi_comment);
    return line;
}

static String encrypted(const char *text, const uint8_t (&key)[16], uint16_t id)
{
    return aesEncryptBase64WithIV(text, key, id);
}
