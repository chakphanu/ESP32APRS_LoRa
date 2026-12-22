#include "reports.h"
#include "aprs/station.h"
#include "aprs/tx.h"

namespace {

void sendStatus(const fw::aprs::Route &route, const char *text, uint8_t channels)
{
    char line[sizeof(txQueueType::Info)];
    fw::aprs::LineWriter out(line, sizeof(line));
    appendHeader(out, route, "APE32L");
    out.append('>').append(text);
    if (out.ok())
        pkgTxPush(line, out.length(), 0, channels);
}

} // namespace

void tracker_status(const char *text)
{
    sendStatus(fw::aprs::trackerRoute(), text, fw::aprs::trackerChannels());
}

void igate_status(const char *text)
{
    sendStatus(fw::aprs::igateRoute(), text, fw::aprs::igateChannels());
}

void digi_status(const char *text)
{
    sendStatus(fw::aprs::digiRoute(), text, fw::aprs::digiChannels());
}
