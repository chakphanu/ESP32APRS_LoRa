#include "display/queue.h"

#if defined OLED || defined ST7735_160x80
struct DisplayPacket
{
    char text[300];
};

static QueueHandle_t dispBuffer = nullptr;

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

cppQueue queTxDisp(sizeof(txDisp), 5, IMPLEMENTATION); // Instantiate queue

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
