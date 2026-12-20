#include "queue_internal.h"

#if defined OLED || defined ST7735_160x80
#include <Arduino.h>
#include <freertos/queue.h>
#include <string.h>
#include "config.h"

static QueueHandle_t dispBuffer = nullptr;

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

bool receiveDisplayPacket(DisplayPacket &packet)
{
    return xQueueReceive(dispBuffer, &packet, 0) == pdPASS;
}

bool hasTxDisplayPacket()
{
    return queTxDisp.getCount() > 0;
}

bool receiveTxDisplayPacket(txDisp &packet)
{
    return queTxDisp.pop(&packet);
}

// RF and APRS-IS can run on different cores. Queue an owned, terminated copy
// and drop the newest popup without blocking either producer when full.
void pushRxDisp(const char *line, size_t length)
{
    if (!dispBuffer)
        return;

    DisplayPacket packet = {};
    if (length >= sizeof(packet.text))
        length = sizeof(packet.text) - 1;
    memcpy(packet.text, line, length);
    if (xQueueSend(dispBuffer, &packet, 0) != pdPASS)
        log_v("RX display queue full");
}

void pushTxDisp(uint8_t ch, const char *name, char *info)
{
    if (!config.tx_display)
        return;

    size_t name_len = strlen(name);
    size_t info_len = strlen(info);
    if ((name_len > 1 && name_len < 12) && (info_len > 1 && info_len < 50))
    {
        txDisp pkg;
        pkg.tx_ch = ch;
        memset(pkg.name, 0, 12);
        memset(pkg.info, 0, 50);
        strncpy(pkg.name, name, name_len);
        strncpy(pkg.info, info, info_len);
        queTxDisp.push(&pkg); // Queue a copy for the display.
    }
}
#endif
