// Exercise the AX.25 handoff without SPI, a radio, or a scheduler.
#include "AX25.h"
#include "CRC-CCIT.h"
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); return false; } } while (0)

static unsigned callbacks;
static bool received;

static void onReceive(const AX25FrameView &frame)
{
    AX25Body body;
    body.assign(frame);
    AX25Msg decoded;
    ax25_unpack(decoded, body);
    ++callbacks;
    received = strcmp(decoded.src.call, "HS5TQA") == 0 && decoded.src.ssid == 1 &&
               decoded.len == 9 && memcmp(decoded.info, ">RX check", 9) == 0;
}

bool runPendingTests()
{
    char outbound[] = "W1AW>APRS,W1BC:>On air";
    char inbound[] = "HS5TQA-1>APRS:>RX check";
    uint8_t expected[255], actual[255], incoming[255], decoded[255];
    ax25frame frame{};
    AX25Ctx ctx{};

    ax25_init(&ctx, onReceive);
    CHECK(ax25_encode(frame, outbound, strlen(outbound)));
    const int txLen = hdlcFrame(expected, sizeof(expected), &ctx, &frame);
    CHECK(txLen == 35);
    CHECK(ax25_encode(frame, inbound, strlen(inbound)));
    const int rxLen = hdlcFrame(incoming, sizeof(incoming), &ctx, &frame);
    CHECK(rxLen > 0);

    // CAD busy: leave the frame in the TX FIFO during one or more receives.
    callbacks = 0;
    ax25_sendBuf(expected, txLen);
    for (unsigned i = 0; i < 3; ++i)
    {
        size_t size = 0;
        received = false;
        hdlcDecodeAX25(decoded, size, incoming, rxLen);
        CHECK(size > 0);
        ax25_reset_context(&ctx, onReceive);
        CHECK(ctx.frame_len == 0 && ctx.crc_in == CRC_CCIT_INIT_VAL);
        memcpy(ctx.buf, decoded, size);
        ctx.frame_len = size;
        ax25_decode(&ctx);
        CHECK(received && callbacks == i + 1);
        CHECK(ax25_stateTx);
    }

    // CAD free: deliver the original bytes once, even if another RX reset
    // occurs after the consumer has already read part of the frame.
    for (int i = 0; i < txLen; ++i)
    {
        if (i == 7)
            ax25_init(&ctx, onReceive);
        int c = tx_getchar();
        CHECK(c != EOF);
        actual[i] = (uint8_t)c;
    }
    CHECK(tx_getchar() == EOF);
    CHECK(memcmp(actual, expected, txLen) == 0);
    size_t size = 0;
    hdlcDecodeAX25(decoded, size, actual, txLen);
    CHECK(size == 32 && fcs_calc(decoded, size - 2) == (decoded[size - 2] | (decoded[size - 1] << 8)));
    ax25_stateTx = false;

    // A producer may be filling the FIFO before publishing ax25_stateTx.
    tx_putchar('A');
    rx_putchar('R');
    ax25_reset_context(&ctx, onReceive);
    CHECK(ctx.hook == onReceive && rx_getchar() == 'R' && rx_getchar() == EOF);
    rx_putchar('S');
    ax25_init(&ctx, nullptr);
    CHECK(ctx.hook == nullptr && !ax25_stateTx);
    CHECK(rx_getchar() == EOF);
    CHECK(tx_getchar() == 'A' && tx_getchar() == EOF);
    // The 350-slot ring still holds 349 bytes. Every byte, including 0xff,
    // survives a retry both after a partial read and after reaching EOF.
    static uint8_t full[349];
    for (size_t i = 0; i < sizeof(full); ++i)
        full[i] = static_cast<uint8_t>(i);
    ax25_sendBuf(full, sizeof(full));
    for (int i = 0; i < 32; ++i)
        CHECK(tx_getchar() == i);
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        tx_rewind();
        ax25_reset_context(&ctx, onReceive);
        CHECK(ax25_stateTx);
        for (uint8_t byte : full)
            CHECK(tx_getchar() == byte);
        CHECK(tx_getchar() == EOF);
    }
    ax25_stateTx = false;
    // The next byte goes into the last physical slot. Reset RX on wrap.
    for (int i = 0; i < txLen; ++i)
        tx_putchar(expected[i]);
    ax25_init(&ctx, onReceive);
    for (int i = 0; i < txLen; ++i)
        CHECK(tx_getchar() == expected[i]);
    CHECK(tx_getchar() == EOF);
    ax25_stateTx = false;
    return true;
}

#ifndef ESP_PLATFORM
int main()
{
    if (!runPendingTests())
        return 1;
    puts("AX.25 pending TX tests passed");
    return 0;
}
#endif
