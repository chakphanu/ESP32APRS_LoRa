#pragma once

#include <Arduino.h>
#include <KISS.h>
#include "bus/uart.h"

// Mirror the received frame using one settings publication and one permitted stream.
inline void mirrorExternalTnc(uint8_t (&pkg)[KISS_MAX_PACKET_LEN], const AX25Body &body,
                              const String &tnc2, bool hasTnc2)
{
    const auto selected = fw::settings::serialSettings();
    if (!selected.tncEnabled || (selected.tncMode != 1 && (selected.tncMode != 2 || !hasTnc2)))
        return;
    const auto port = fw::bus::serialPort(selected, fw::bus::SerialRole::Tnc, fw::bus::UartDirection::Tx);
    if (!port)
        return;
    if (selected.tncMode == 1)
    {
        const size_t sz = kiss_wrapper(pkg, body);
        port.stream->write(pkg, sz);
    }
    else
        port.stream->println(tnc2);
}
