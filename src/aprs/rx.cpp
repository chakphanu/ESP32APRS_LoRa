#include "rx_internal.h"
#include "app/memory_ledger.h"
#include "app/statistics.h"
#include <LibAPRSesp.h>
#include <atomic>
#include <freertos/queue.h>

static QueueHandle_t rxQueue = nullptr;
static std::atomic<uint32_t> fromRadio{0};
uint32_t radioFrames() { return fromRadio; }

uint8_t *packetData;

void initRxQueue()
{
    // RF polling, serial and Bluetooth KISS enqueue validated raw bodies.
    static constexpr UBaseType_t rxDepth = 5;
    static StaticQueue_t rxControl;
    static uint8_t rxStorage[rxDepth * sizeof(rxPkgType)];
    rxQueue = xQueueCreateStatic(rxDepth, sizeof(rxPkgType), rxStorage, &rxControl);
    if (!rxQueue)
        log_e("RX packet queue unavailable");
    fw::memory::noteMemory("Received packet queue", fw::memory::Kind::Fixed, sizeof(rxStorage));
}

bool receiveRxPacket(rxPkgType &packet)
{
    return rxQueue && xQueueReceive(rxQueue, &packet, 0) == pdPASS;
}

// Both AX.25 decoders run in task context. Each hook identifies its own source.
static void queueRxMessage(const AX25FrameView &frame, const rfRxInfoType &rf)
{
    rxPkgType pkg;
    pkg.rf = rf;
    pkg.body.assign(frame);
    // A single nonblocking send owns the copy or drops the newest frame.
    if (rxQueue && xQueueSend(rxQueue, &pkg, 0) == pdPASS)
        status.rxCount++;
    else
        status.dropCount++;
    status.allCount++;
    // igateTLM.RX++;
}

void aprs_rf_callback(const AX25FrameView &frame)
{
    ++fromRadio;
    queueRxMessage(frame, APRS_frameRxInfo());
}

// The KISS decoder has no RF measurements.
void aprs_msg_callback(const AX25FrameView &frame)
{
    queueRxMessage(frame, {});
}

// Expand optional requests only in the application copy. Rebuild from the
// original body if any expansion fails after an earlier one succeeded.
void prepareRxMessage(AX25Msg &msg, const rxPkgType &packet)
{
    ax25_unpack(msg, packet.body);
    if (!packet.rf.rfch || !msg.len ||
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
        {
            if (appended)
                ax25_unpack(msg, packet.body);
            return;
        }
        memmove(match, match + remove, msg.len - (match - text) - remove);
        msg.len -= remove;
        if (appended)
            text[msg.len++] = ' ';
        memcpy(text + msg.len, field, n + 1);
        msg.len += n;
        appended = true;
    }
}
