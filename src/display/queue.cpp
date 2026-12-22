#include "queue_internal.h"

#if defined OLED || defined ST7735_160x80
#include <Arduino.h>
#include <freertos/queue.h>
#include <string.h>
#include "aprs/packet_type.h"
#include "aprs/telemetry_owner.h"
#include "config.h"
#include "messaging/message_text.h"
#include "popup_queue.h"

static QueueHandle_t dispBuffer = nullptr;

namespace {
portMUX_TYPE txQueueMux = portMUX_INITIALIZER_UNLOCKED;

fw::display::PopupQueue<txDisp, 5> txPopups;

// For the short copies of the queue, never while something is drawn.
class TxQueueGuard
{
public:
    TxQueueGuard() { portENTER_CRITICAL(&txQueueMux); }
    ~TxQueueGuard() { portEXIT_CRITICAL(&txQueueMux); }
    TxQueueGuard(const TxQueueGuard &) = delete;
    TxQueueGuard &operator=(const TxQueueGuard &) = delete;
};
} // namespace


void initDisplayQueue()
{
    static constexpr UBaseType_t displayDepth = 3;
    static StaticQueue_t displayQueue;
    static uint8_t displayStorage[displayDepth * sizeof(DisplayPacket)];
    dispBuffer = xQueueCreateStatic(displayDepth, sizeof(DisplayPacket), displayStorage, &displayQueue);
    if (!dispBuffer)
        log_e("RX display queue unavailable");
}

bool hasRxDisplayPacket()
{
    return dispBuffer && uxQueueMessagesWaiting(dispBuffer) > 0;
}

// The display loop is the sole consumer. Producers drop the newest item on
// overflow, so a peeked head stays queued until the loop commits its render.
bool peekDisplayPacket(DisplayPacket &packet)
{
    return dispBuffer && xQueuePeek(dispBuffer, &packet, 0) == pdPASS;
}

bool receiveDisplayPacket(DisplayPacket &packet)
{
    return xQueueReceive(dispBuffer, &packet, 0) == pdPASS;
}

uint32_t peekTxDisplayPacket(txDisp &packet)
{
    const TxQueueGuard guard;
    return txPopups.peek(packet);
}

void removeTxDisplayPacket(uint32_t ticket)
{
    const TxQueueGuard guard;
    txPopups.remove(ticket);
}

// A text without a data type can hold a position, as that of an X1J digipeater, or
// a status (APRS101 pages 18 and 89). pkgType() has no kind for it, or takes a T for
// telemetry. That stays so, because it also decides what is forwarded.
static bool filterWants(const char *line, size_t length, uint16_t type)
{
    if (type & FILTER_TELEMETRY)
    {
        const auto payload = fw::aprs::tnc2Payload(line, length);
        if (payload.info && payload.info[0] == 'T' && payload.info + 1 < payload.end && payload.info[1] != '#')
            type &= ~FILTER_TELEMETRY;
    }
    if (!(type & ~FILTER_THIRDPARTY))
        type |= FILTER_POSITION | FILTER_STATUS;
    return type & config.dispFilter;
}

// An answer to a message of ours is nothing to read.
static bool isMessageToUs(std::string_view line)
{
    fw::messages::Incoming message;
    return fw::messages::parseMessage(line, message) && message.isTo(config.msg_mycall) && !message.ack && !message.rejected;
}

// RF and APRS-IS can run on different cores. Queue an owned, terminated copy
// and drop the newest popup without blocking either producer when full.
void pushRxDisp(const char *line, size_t length, uint16_t type)
{
    if (!dispBuffer || !config.rx_display || !filterWants(line, length, type))
        return;

    DisplayPacket packet = {};
    packet.toUs = isMessageToUs({line, length});
    if (length >= sizeof(packet.text))
        length = sizeof(packet.text) - 1;
    memcpy(packet.text, line, length);
    if (xQueueSend(dispBuffer, &packet, 0) != pdPASS)
        log_v("RX display queue full");
}

// The newest matters: one of the same kind that still waits is out of date.
void pushTxDisp(uint8_t ch, const char *name, char *info)
{
    if (!config.tx_display)
        return;

    size_t name_len = strlen(name);
    size_t info_len = strlen(info);
    if ((name_len > 1 && name_len < sizeof(txDisp::name)) && (info_len > 1 && info_len < sizeof(txDisp::info)))
    {
        txDisp pkg = {};
        pkg.tx_ch = ch;
        memcpy(pkg.name, name, name_len);
        memcpy(pkg.info, info, info_len);
        const auto sameKind = [&pkg](const txDisp &other) { return other.tx_ch == pkg.tx_ch && !strcmp(other.name, pkg.name); };
        const TxQueueGuard guard;
        txPopups.dropOldest(sameKind);
        if (!txPopups.push(pkg))
        {
            txPopups.dropOldest([](const txDisp &) { return true; });
            txPopups.push(pkg);
        }
    }
}
#endif
