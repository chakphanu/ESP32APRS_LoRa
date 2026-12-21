#include "weather.h"
#include "csv.h"
#include "aprs/tx.h"
#include "config.h"
#include <Arduino.h>

bool getCSV2Wx(String stream)
{
    if (!fw::wx::parseCsv(stream.c_str(), weather))
        return false;

    // Preserve the existing report refresh and routing of a recognized stream.
    char payload[300];
    const int length = getRawWx(payload, sizeof(payload));
    if (length)
    {
        uint8_t channels = 0;
        if (config.wx_2rf) channels |= RF_CHANNEL;
        if (config.wx_2inet) channels |= INET_CHANNEL;
#ifdef RF2
        if (config.wx_2rf2) channels |= RF2_CHANNEL;
#endif
        pkgTxPush(payload, static_cast<size_t>(length), 0, channels);
    }
    return true;
}
