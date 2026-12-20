static QueueHandle_t rxQueue = nullptr;

uint8_t *packetData;
// Both AX.25 decoders run in task context. Each hook identifies its own source.
static void queueRxMessage(const AX25Msg &msg, const rfRxInfoType &rf)
{
    rxPkgType pkg;
    pkg.rf = rf;
    pkg.annotate = rf.rfch != 0;
    pkg.msg = msg;
    // A single nonblocking send owns the copy or drops the newest frame.
    if (rxQueue && xQueueSend(rxQueue, &pkg, 0) == pdPASS)
        status.rxCount++;
    else
        status.dropCount++;
    status.allCount++;
    // igateTLM.RX++;
}

void aprs_rf_callback(AX25Msg *msg)
{
    queueRxMessage(*msg, {rfch, rssi, snr, freqErr});
}

// The KISS decoder has no RF measurements.
void aprs_msg_callback(AX25Msg *msg)
{
    queueRxMessage(*msg, {});
}

// Expand the tracker's optional report requests in taskAPRS. Use the
// dequeued copy as scratch and keep the complete input if any field fails.
static void prepareRxMessage(AX25Msg &out, rxPkgType &packet)
{
    AX25Msg &msg = packet.msg;
    out = msg;
    if (!packet.annotate || !msg.len || msg.len > AX25_MAX_INFO_LEN ||
        memchr(msg.info, 0, msg.len) || !memchr(msg.info, '?', msg.len))
        return;

    char *text = reinterpret_cast<char *>(msg.info);
    text[msg.len] = 0;
    const char *const requests[] = {"?RSSI", "?SNR", "?FREQ"};
    bool appended = false;
    for (unsigned i = 0; i < 3; ++i)
    {
        char *match = nullptr;
        for (char *p = text; (p = strstr(p, requests[i])); ++p)
            match = p;
        if (!match || match == text)
            continue;

        char field[40];
        const int n = i == 0 ? snprintf(field, sizeof(field), "[RSSI:%.1fdBm]", packet.rf.rssi)
                    : i == 1 ? snprintf(field, sizeof(field), "[SNR:%.1fdBm]", packet.rf.snr)
                             : snprintf(field, sizeof(field), "[FREQERR:%dHz]", (int)packet.rf.freqErr);
        const size_t remove = strlen(requests[i]);
        if (n <= 0 || (size_t)n >= sizeof(field) ||
            msg.len - remove + appended + n > AX25_MAX_INFO_LEN)
            return;
        memmove(match, match + remove, msg.len - (match - text) - remove);
        msg.len -= remove;
        if (appended)
            text[msg.len++] = ' ';
        memcpy(text + msg.len, field, n + 1);
        msg.len += n;
        appended = true;
    }
    if (appended)
    {
        memcpy(out.info, msg.info, msg.len + 1);
        out.len = msg.len;
    }
}
