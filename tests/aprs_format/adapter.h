#pragma once

// The only part of this test that knows the formatter interfaces. The recorded
// lines stay the same when these calls change.
#include "aprs/reports.h"
#include <cassert>
#include "message.h"
#include "messaging/message_cipher.h"
#include "messaging/signed_at.h"

// Received lines are not part of this test.
fw::signed_at::Receiver::Taken fw::signed_at::offer(std::string_view, std::string_view, std::string_view) { return Receiver::Taken::Chat; }

template <typename Position>
static String reportLine(size_t (*format)(const Position &, std::string_view, char *, size_t),
                         const Position &position, const char *extra)
{
    char line[sizeof(txQueueType::Info)];
    memset(line, '#', sizeof(line));
    const size_t length = format(position, extra, line, sizeof(line));
    assert(length && length == strlen(line));
    return line;
}

static String trackerLine(const fw::position::PositionData &fix, const char *extra)
{
    return reportLine(trackerReport, fix, extra);
}

static String fixedTrackerLine(const char *extra)
{
    char line[sizeof(txQueueType::Info)];
    const size_t length = fixedTrackerReport(extra, line, sizeof(line));
    assert(length && length == strlen(line));
    return line;
}

static String igateLine(double lat, double lon, double alt, const char *extra)
{
    return reportLine(igateReport, {lat, lon, alt}, extra);
}

static String digiLine(double lat, double lon, double alt, const char *extra)
{
    return reportLine(digiReport, {lat, lon, alt}, extra);
}

static String encrypted(const char *text, const uint8_t (&bytes)[16], uint16_t id)
{
    fw::messages::MessageKey key;
    memcpy(key.bytes, bytes, sizeof(key.bytes));
    char out[256];
    fw::messages::encryptText(text, key, config.msg_mycall, id, out, sizeof(out));
    return out;
}
