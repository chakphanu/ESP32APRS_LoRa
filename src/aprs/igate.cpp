/*
 Name:		ESP32APRS
 Created:	13-10-2023 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "igate.h"
#include "igate_identity.h"
#include "igate_uplink.h"
#include "network/aprs_is.h"

// INET-to-RF uses the primary radio. An unwrapped third-party origin
// was not heard directly, so do not advertise a message return route.
// https://www.aprs-is.net/q.aspx (Client Generated)
static bool returnsMessages(const fw::aprs::UplinkPacket &uplink)
{
    const bool txMode = config.rf.mode == RF_MODE_LoRa || config.rf.mode == RF_MODE_G3RUH ||
                        config.rf.mode == RF_MODE_GFSK;
    return uplink.origin.empty() && config.inet2rf && (config.inet2rfFilter & FILTER_MESSAGE) &&
           config.rf.en && txMode && strlen(config.igate_mycall) <= 6;
}

// taskAPRS counts what is refused here, and the queue what became of the others. With a wrong
// passcode the server takes nothing. Any other login may still come while the packet waits.
int igateProcess(const AX25Msg &packet)
{
    if (aprsIsState() == AprsIsState::ReadOnly)
        return 0;
    fw::aprs::UplinkPacket uplink;
    char station[10];
    if (!fw::aprs::acceptUplink(packet, uplink) ||
        !formatIgateCall(station, config.igate_mycall, config.igate_ssid))
        return 0;

    char line[sizeof(txQueueType::Info)];
    const size_t length = fw::aprs::formatUplink(packet, uplink, station, returnsMessages(uplink), line, sizeof(line));
    if (!length || !pkgTxPushHeard(line, length))
        return 0;
    log_d("RF2INET: %s", line);
    return 1;
}
