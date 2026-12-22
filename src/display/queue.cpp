#include "queue_internal.h"
#include "display/present.h"

#if FW_HAS_DISPLAY
#include <Arduino.h>
#include <string.h>
#include "aprs/packet_type.h"
#include "aprs/telemetry_owner.h"
#include "config.h"
#include "messaging/message_text.h"
#include "popup_queue.h"

namespace {
portMUX_TYPE queueMux = portMUX_INITIALIZER_UNLOCKED;

fw::display::PopupQueue<DisplayPacket, 3> rxPopups;
fw::display::PopupQueue<txDisp, 5> txPopups;

// For the short copies of the queues, never while something is drawn.
class QueueGuard
{
public:
    QueueGuard() { portENTER_CRITICAL(&queueMux); }
    ~QueueGuard() { portEXIT_CRITICAL(&queueMux); }
    QueueGuard(const QueueGuard &) = delete;
    QueueGuard &operator=(const QueueGuard &) = delete;
};
} // namespace

uint32_t peekDisplayPacket(DisplayPacket &packet)
{
    const QueueGuard guard;
    return rxPopups.peek(packet);
}

void removeDisplayPacket(uint32_t ticket)
{
    const QueueGuard guard;
    rxPopups.remove(ticket);
}

uint32_t peekTxDisplayPacket(txDisp &packet)
{
    const QueueGuard guard;
    return txPopups.peek(packet);
}

void removeTxDisplayPacket(uint32_t ticket)
{
    const QueueGuard guard;
    txPopups.remove(ticket);
}

void dropDisplayPackets()
{
    const QueueGuard guard;
    while (rxPopups.dropOldest([](const DisplayPacket &packet) { return !packet.toUs; }))
        ;
    while (txPopups.dropOldest([](const txDisp &) { return true; }))
        ;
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

// RF and APRS-IS can run on different cores. Queue an owned, terminated copy without
// blocking either producer. When the queue is full the new popup is dropped, but a message
// to this station always gets in, if it must be for an older message.
void pushRxDisp(const char *line, size_t length, uint16_t type)
{
    if (!config.rx_display || !filterWants(line, length, type))
        return;

    DisplayPacket packet = {};
    packet.toUs = isMessageToUs({line, length});
    if (length >= sizeof(packet.text))
        length = sizeof(packet.text) - 1;
    memcpy(packet.text, line, length);
    const QueueGuard guard;
    if (rxPopups.push(packet) || !packet.toUs)
        return;
    if (!rxPopups.dropOldest([](const DisplayPacket &other) { return !other.toUs; }))
        rxPopups.dropOldest([](const DisplayPacket &) { return true; });
    rxPopups.push(packet);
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
        const QueueGuard guard;
        txPopups.dropOldest(sameKind);
        if (!txPopups.push(pkg))
        {
            txPopups.dropOldest([](const txDisp &) { return true; });
            txPopups.push(pkg);
        }
    }
}
#endif
